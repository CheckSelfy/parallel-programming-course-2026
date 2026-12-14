#include "versions.hpp"

#include <atomic>
#include <chrono>
#include <thread>

namespace stage1 {
namespace {

using clock_type = std::chrono::steady_clock;

double elapsed_ms(clock_type::time_point since) {
    return std::chrono::duration<double, std::milli>(clock_type::now() - since).count();
}

query_result merge_contexts(std::vector<query_context>& contexts, clock_type::time_point started) {
    query_result result;
    for (auto& context : contexts) {
        result.route_count += context.route_count();
        result.best.merge(context.best());
        result.threads.push_back(context.stats());
    }
    result.ms = elapsed_ms(started);
    return result;
}

}  // namespace

query_result run_sequential(const schedule& s, const flight_index& index, const query& q,
                            int from_airport, int to_airport) {
    auto started = clock_type::now();
    std::vector<query_context> contexts;
    contexts.emplace_back(s, index, from_airport, to_airport);
    query_context& context = contexts[0];
    auto [first, last] = index.departure_slice(s, from_airport, q.day);
    for (uint32_t i = first; i < last; i++) context.process_first_flight(index.flight_at(i));
    context.stats().busy_ms = elapsed_ms(started);
    return merge_contexts(contexts, started);
}

query_result run_static_split(const schedule& s, const flight_index& index, const query& q,
                              int from_airport, int to_airport, int thread_count) {
    auto started = clock_type::now();
    auto [first, last] = index.departure_slice(s, from_airport, q.day);
    uint32_t flight_count = last - first;
    std::vector<query_context> contexts;
    for (int t = 0; t < thread_count; t++) contexts.emplace_back(s, index, from_airport, to_airport);
    std::vector<std::thread> threads;
    for (int t = 0; t < thread_count; t++)
        threads.emplace_back([&, t] {
            auto busy_since = clock_type::now();
            uint32_t lo = first + (uint64_t)flight_count * t / thread_count;
            uint32_t hi = first + (uint64_t)flight_count * (t + 1) / thread_count;
            for (uint32_t i = lo; i < hi; i++) contexts[t].process_first_flight(index.flight_at(i));
            contexts[t].stats().busy_ms = elapsed_ms(busy_since);
        });
    for (auto& thread : threads) thread.join();
    return merge_contexts(contexts, started);
}

query_result run_dynamic_pool(const schedule& s, const flight_index& index, const query& q,
                              int from_airport, int to_airport, int thread_count, uint32_t chunk) {
    auto started = clock_type::now();
    auto [first, last] = index.departure_slice(s, from_airport, q.day);
    struct task {
        uint32_t first_flight, lo, hi;
    };
    std::vector<task> tasks;
    for (uint32_t i = first; i < last; i++) {
        uint32_t flight = index.flight_at(i);
        if (s.to[flight] == to_airport) {
            tasks.push_back({flight, 0, 0});
            continue;
        }
        auto [lo, hi] = index.connection_window(s, flight);
        if (lo == hi) tasks.push_back({flight, lo, lo});
        for (uint32_t p = lo; p < hi; p += chunk) tasks.push_back({flight, p, std::min(p + chunk, hi)});
    }
    std::atomic<uint32_t> next{0};
    std::vector<query_context> contexts;
    for (int t = 0; t < thread_count; t++) contexts.emplace_back(s, index, from_airport, to_airport);
    std::vector<std::thread> threads;
    for (int t = 0; t < thread_count; t++)
        threads.emplace_back([&, t] {
            auto busy_since = clock_type::now();
            while (true) {
                uint32_t i = next.fetch_add(1, std::memory_order_relaxed);
                if (i >= tasks.size()) break;
                const task& current = tasks[i];
                if (s.to[current.first_flight] == to_airport)
                    contexts[t].process_direct_flight(current.first_flight);
                else
                    contexts[t].process_connection_flights(current.first_flight, current.lo, current.hi);
            }
            contexts[t].stats().busy_ms = elapsed_ms(busy_since);
        });
    for (auto& thread : threads) thread.join();
    return merge_contexts(contexts, started);
}

}  // namespace stage1
