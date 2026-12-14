#include <deque>
#include <optional>
#include <unordered_map>

#include <boost/asio.hpp>

#include "agg_common.hpp"

namespace {

namespace asio = boost::asio;
using namespace lab3;
using namespace stage2;
using namespace std::chrono_literals;

class coro_aggregator : public aggregator {
    struct gate {
        int limit;
        int inflight;
        std::deque<asio::any_completion_handler<void()>> waiters;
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
        int pending;
        bool finalized = false;
        std::deque<asio::cancellation_signal> signals;
        std::shared_ptr<asio::steady_timer> timer;
    };

public:
    explicit coro_aggregator(kit& k) : kit_(k) {
        margin_ = std::chrono::milliseconds(k.int_option("margin", 10));
        for (auto& [airline, limit] : k.limits) gates_.emplace(airline, gate{limit, 0, {}});
        guard_.emplace(io_.get_executor());
        io_thread_ = std::thread([this] { io_.run(); });
    }

    ~coro_aggregator() override {
        guard_.reset();
        io_.stop();
        io_thread_.join();
    }

    void search(std::shared_ptr<const lab3::search> s, std::function<void(answer)> done) override {
        auto state = std::make_shared<search_state>(std::move(s), std::move(done));
        asio::post(io_, [this, state] { start(state); });
    }

private:
    asio::awaitable<void> acquire(gate& g) {
        if (g.inflight < g.limit) {
            g.inflight++;
            co_return;
        }
        co_await asio::async_initiate<decltype(asio::use_awaitable), void()>(
            [&g](auto handler) { g.waiters.emplace_back(std::move(handler)); }, asio::use_awaitable);
    }

    void release(gate& g) {
        if (!g.waiters.empty()) {
            auto handler = std::move(g.waiters.front());
            g.waiters.pop_front();
            asio::post(io_, std::move(handler));
        } else {
            g.inflight--;
        }
    }

    void start(const std::shared_ptr<search_state>& state) {
        state->timer = std::make_shared<asio::steady_timer>(io_, state->search->deadline - margin_);
        state->timer->async_wait([this, state](boost::system::error_code ec) {
            if (!ec) finalize(state);
        });
        for (int i = 0; i < state->plan.key_count(); i++) state->signals.emplace_back();
        for (int i = 0; i < state->plan.key_count(); i++)
            asio::co_spawn(io_, run_key(state, i),
                           asio::bind_cancellation_slot(state->signals[i].slot(), asio::detached));
    }

    asio::awaitable<void> run_key(std::shared_ptr<search_state> state, int key_index) {
        const price_key& key = state->plan.key(key_index);
        gate& g = gates_.at(key.airline);
        co_await acquire(g);
        auto cutoff = state->search->deadline - margin_;
        if (!state->finalized) {
            while (true) {
                if (state->finalized || clock::now() >= cutoff) break;
                price_result r = co_await kit_.client.async_get(key, state->search->id);
                if (r.ok()) {
                    state->results[key_index] = {true, std::move(r.flights)};
                    break;
                }
                if (r.k == price_result::kind::timeout) break;   // cancelled by finalize
                if (r.k == price_result::kind::err) continue;    // retry while time is left
                // LIMIT should never happen behind the gate; back off briefly
                asio::steady_timer pause(co_await asio::this_coro::executor, 1ms);
                co_await pause.async_wait(asio::as_tuple(asio::use_awaitable));
            }
        }
        release(g);
        if (--state->pending == 0) finalize(state);
    }

    void finalize(const std::shared_ptr<search_state>& state) {
        if (state->finalized) return;
        state->finalized = true;
        state->timer->cancel();
        for (auto& signal : state->signals)
            signal.emit(asio::cancellation_type::all);
        state->done(answer::of(*state->search,
                               state->plan.build_results(*state->search, state->results)));
    }

    kit& kit_;
    std::chrono::milliseconds margin_;
    std::unordered_map<std::string, gate> gates_;
    asio::io_context io_;
    std::optional<asio::executor_work_guard<asio::io_context::executor_type>> guard_;
    std::thread io_thread_;
};

LAB3_REGISTER("coro", coro_aggregator);

}  // namespace
