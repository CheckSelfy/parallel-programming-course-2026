#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <stop_token>
#include <thread>

#include "agg_common.hpp"

namespace {

using namespace lab3;
using namespace stage2;
using namespace std::chrono_literals;

class blocking_aggregator : public aggregator {
    struct gate {
        int limit = 0, inflight = 0;
        std::mutex mutex;
        std::condition_variable cv;
    };

    struct search_state {
        search_state(std::shared_ptr<const lab3::search> s, std::function<void(answer)> on_done)
            : search(std::move(s)),
              done(std::move(on_done)),
              plan(*search),
              results(plan.key_count()),
              pending(plan.key_count()) {}

        std::shared_ptr<const lab3::search> search;
        std::function<void(answer)> done;
        search_plan plan;
        std::vector<key_result> results;
        std::mutex results_mutex;
        std::atomic<int> pending;
        std::atomic<bool> finalized{false};
        std::stop_source stop;
        std::atomic<int> inflight{0};
        std::mutex drain_mutex;
        std::condition_variable drain_cv;
    };

public:
    explicit blocking_aggregator(kit& k) : kit_(k) {
        int pool = k.int_option("pool", 256);
        margin_ = std::chrono::milliseconds(k.int_option("margin", 12));
        for (auto& [airline, limit] : k.limits) gates_[airline].limit = limit;
        for (int i = 0; i < pool; i++) workers_.emplace_back([this] { worker_loop(); });
        timer_ = std::thread([this] { timer_loop(); });
    }

    ~blocking_aggregator() override {
        {
            std::lock_guard lock(queue_mutex_);
            stopping_ = true;
        }
        queue_cv_.notify_all();
        timer_cv_.notify_all();
        for (auto& worker : workers_) worker.join();
        timer_.join();
    }

    void search(std::shared_ptr<const lab3::search> s, std::function<void(answer)> done) override {
        auto state = std::make_shared<search_state>(std::move(s), std::move(done));
        {
            std::lock_guard lock(timer_mutex_);
            timers_.emplace(state->search->deadline - margin_, state);
        }
        timer_cv_.notify_one();
        {
            std::lock_guard lock(queue_mutex_);
            for (int i = 0; i < state->plan.key_count(); i++) queue_.emplace_back(state, i);
        }
        queue_cv_.notify_all();
    }

private:
    bool acquire(gate& g, clock::time_point cutoff, std::stop_token stop) {
        std::unique_lock lock(g.mutex);
        std::stop_callback on_stop(stop, [&] { g.cv.notify_all(); });
        while (g.inflight >= g.limit) {
            if (stop.stop_requested()) return false;
            if (g.cv.wait_until(lock, cutoff) == std::cv_status::timeout) return false;
        }
        if (stop.stop_requested()) return false;
        g.inflight++;
        return true;
    }

    void release(gate& g) {
        {
            std::lock_guard lock(g.mutex);
            g.inflight--;
        }
        g.cv.notify_one();
    }

    void run_task(const std::shared_ptr<search_state>& state, int key_index) {
        const price_key& key = state->plan.key(key_index);
        auto cutoff = state->search->deadline - margin_;
        key_result result;
        gate& g = gates_.at(key.airline);
        if (!state->finalized.load(std::memory_order_acquire) &&
            acquire(g, cutoff, state->stop.get_token())) {
            while (true) {
                state->inflight.fetch_add(1, std::memory_order_acq_rel);
                auto now = clock::now();
                if (state->stop.stop_requested() || now >= cutoff) {
                    if (state->inflight.fetch_sub(1, std::memory_order_acq_rel) == 1) {
                        std::lock_guard lock(state->drain_mutex);
                        state->drain_cv.notify_all();
                    }
                    break;
                }
                price_result r =
                    kit_.client.get(key, state->search->id, cutoff - now, state->stop.get_token());
                if (state->inflight.fetch_sub(1, std::memory_order_acq_rel) == 1) {
                    std::lock_guard lock(state->drain_mutex);
                    state->drain_cv.notify_all();
                }
                if (r.ok()) {
                    result.answered = true;
                    result.prices = std::move(r.flights);
                    break;
                }
                if (r.k == price_result::kind::timeout) break;
                if (r.k == price_result::kind::err && clock::now() < cutoff - 2ms) continue;
                if (r.k == price_result::kind::limit) {   // the gate should prevent this; retry gently
                    std::this_thread::sleep_for(1ms);
                    if (clock::now() < cutoff - 2ms) continue;
                }
                break;
            }
            release(g);
        }
        {
            std::lock_guard lock(state->results_mutex);
            state->results[key_index] = std::move(result);
        }
        if (state->pending.fetch_sub(1, std::memory_order_acq_rel) == 1) finalize(state);
    }

    void finalize(const std::shared_ptr<search_state>& state) {
        if (state->finalized.exchange(true)) return;
        state->stop.request_stop();   // every in-flight get wakes up and sends CANCEL before returning
        {
            std::unique_lock lock(state->drain_mutex);
            state->drain_cv.wait_for(lock, margin_ - 2ms, [&] { return state->inflight.load() == 0; });
        }
        std::vector<key_result> results;
        {
            std::lock_guard lock(state->results_mutex);
            results = state->results;
        }
        state->done(answer::of(*state->search, state->plan.build_results(*state->search, results)));
    }

    void worker_loop() {
        while (true) {
            std::pair<std::shared_ptr<search_state>, int> task;
            {
                std::unique_lock lock(queue_mutex_);
                queue_cv_.wait(lock, [&] { return stopping_ || !queue_.empty(); });
                if (stopping_) return;
                task = std::move(queue_.front());
                queue_.pop_front();
            }
            run_task(task.first, task.second);
        }
    }

    void timer_loop() {
        std::unique_lock lock(timer_mutex_);
        while (!stopping_) {
            if (timers_.empty()) {
                timer_cv_.wait(lock, [&] { return stopping_ || !timers_.empty(); });
                continue;
            }
            auto nearest = timers_.begin();
            if (nearest->first > clock::now()) {
                timer_cv_.wait_until(lock, nearest->first);
                continue;
            }
            auto state = nearest->second;
            timers_.erase(nearest);
            lock.unlock();
            finalize(state);
            lock.lock();
        }
    }

    kit& kit_;
    std::chrono::milliseconds margin_;
    std::map<std::string, gate> gates_;
    std::vector<std::thread> workers_;
    std::thread timer_;
    std::mutex queue_mutex_;
    std::condition_variable queue_cv_;
    std::deque<std::pair<std::shared_ptr<search_state>, int>> queue_;
    std::atomic<bool> stopping_{false};
    std::mutex timer_mutex_;
    std::condition_variable timer_cv_;
    std::multimap<clock::time_point, std::shared_ptr<search_state>> timers_;
};

LAB3_REGISTER("blocking", blocking_aggregator);

}  // namespace
