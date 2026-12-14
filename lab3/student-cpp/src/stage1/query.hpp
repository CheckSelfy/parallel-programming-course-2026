// The route search of one query: walks first and second flights, counts third flights through
// the segment tree, keeps the top-10 routes.
#pragma once
#include <cstdint>
#include <string>

#include "flight_index.hpp"
#include "schedule.hpp"

namespace stage1 {

struct query {
    std::string from, to;
    int day;
};

struct route_candidate {
    int32_t price = 0, duration = 0;
    int32_t flight_ids[3] = {0, 0, 0};
    int flight_count = 0;

    bool operator<(const route_candidate& other) const noexcept {
        if (price != other.price) return price < other.price;
        if (duration != other.duration) return duration < other.duration;
        for (int k = 0; k < 3; k++) {
            int32_t a = k < flight_count ? flight_ids[k] : INT32_MAX;
            int32_t b = k < other.flight_count ? other.flight_ids[k] : INT32_MAX;
            if (a != b) return a < b;
        }
        return false;
    }
};

class best_routes {
public:
    void add(const route_candidate& candidate);
    void merge(const best_routes& other);
    int size() const { return size_; }
    const route_candidate& operator[](int i) const { return routes_[i]; }

private:
    route_candidate routes_[kTopSize];
    int size_ = 0;
};

struct thread_stats {
    uint64_t first_flights = 0, second_flights = 0, routes = 0;
    double busy_ms = 0;
};

class query_context {
public:
    query_context(const schedule& s, const flight_index& index, int from_airport, int to_airport);

    void process_first_flight(uint32_t flight);
    void process_direct_flight(uint32_t flight);
    void process_connection_flights(uint32_t first_flight, uint32_t lo, uint32_t hi);

    uint64_t route_count() const { return route_count_; }
    const best_routes& best() const { return best_; }
    thread_stats& stats() { return stats_; }

private:
    void process_third_flights(uint32_t first_flight, uint32_t second_flight, int via_airport);

    const schedule& schedule_;
    const flight_index& index_;
    int from_airport_, to_airport_;
    uint64_t route_count_ = 0;
    best_routes best_;
    thread_stats stats_;
};

}  // namespace stage1
