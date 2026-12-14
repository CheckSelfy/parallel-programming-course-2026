#include "query.hpp"

namespace stage1 {

void best_routes::add(const route_candidate& candidate) {
    if (size_ == kTopSize && !(candidate < routes_[kTopSize - 1])) return;
    int j = size_ < kTopSize ? size_++ : kTopSize - 1;
    while (j > 0 && candidate < routes_[j - 1]) {
        routes_[j] = routes_[j - 1];
        j--;
    }
    routes_[j] = candidate;
}

void best_routes::merge(const best_routes& other) {
    for (int i = 0; i < other.size(); i++) add(other[i]);
}

query_context::query_context(const schedule& s, const flight_index& index, int from_airport,
                             int to_airport)
    : schedule_(s), index_(index), from_airport_(from_airport), to_airport_(to_airport) {}

void query_context::process_first_flight(uint32_t flight) {
    if (schedule_.to[flight] == to_airport_) {
        process_direct_flight(flight);
        return;
    }
    stats_.first_flights++;
    auto [lo, hi] = index_.connection_window(schedule_, flight);
    process_connection_flights(flight, lo, hi);
}

void query_context::process_direct_flight(uint32_t flight) {
    stats_.first_flights++;
    route_count_++;
    stats_.routes++;
    best_.add({schedule_.price[flight], schedule_.arr[flight] - schedule_.dep[flight],
               {(int32_t)flight, 0, 0}, 1});
}

void query_context::process_connection_flights(uint32_t first_flight, uint32_t lo, uint32_t hi) {
    int32_t dep1 = schedule_.dep[first_flight], price1 = schedule_.price[first_flight];
    int first_arrival = schedule_.to[first_flight];
    for (uint32_t i = lo; i < hi; i++) {
        uint32_t second = index_.flight_at(i);
        stats_.second_flights++;
        int via = schedule_.to[second];
        if (via == from_airport_ || via == first_arrival) continue;
        if (via == to_airport_) {
            route_count_++;
            stats_.routes++;
            best_.add({price1 + schedule_.price[second], schedule_.arr[second] - dep1,
                       {(int32_t)first_flight, (int32_t)second, 0}, 2});
            continue;
        }
        process_third_flights(first_flight, second, via);
    }
}

void query_context::process_third_flights(uint32_t first_flight, uint32_t second_flight,
                                          int via_airport) {
    int32_t arr2 = schedule_.arr[second_flight];
    auto [l, r] = index_.segment_window(schedule_, via_airport, to_airport_, arr2 + 60, arr2 + 360);
    route_count_ += r - l;
    stats_.routes += r - l;
    if (r == l) return;
    top_flights third;
    index_.collect_best(schedule_, l, r, third);
    for (int k = 0; k < third.size(); k++) {
        uint32_t f3 = third[k];
        best_.add({schedule_.price[first_flight] + schedule_.price[second_flight] + schedule_.price[f3],
                   schedule_.arr[f3] - schedule_.dep[first_flight],
                   {(int32_t)first_flight, (int32_t)second_flight, (int32_t)f3}, 3});
    }
}

}  // namespace stage1
