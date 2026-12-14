#pragma once
#include <vector>

#include "query.hpp"

namespace stage1 {

struct query_result {
    uint64_t route_count = 0;
    best_routes best;
    double ms = 0;
    std::vector<thread_stats> threads;
};

query_result run_sequential(const schedule& s, const flight_index& index, const query& q,
                            int from_airport, int to_airport);
query_result run_static_split(const schedule& s, const flight_index& index, const query& q,
                              int from_airport, int to_airport, int thread_count);
query_result run_dynamic_pool(const schedule& s, const flight_index& index, const query& q,
                              int from_airport, int to_airport, int thread_count, uint32_t chunk);

}  // namespace stage1
