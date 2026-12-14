#pragma once
#include <array>
#include <cstdint>
#include <utility>
#include <vector>

#include "schedule.hpp"

namespace stage1 {

constexpr uint32_t kNoFlight = 0xFFFFFFFFu;
constexpr int kTopSize = 10;
constexpr uint32_t kDirectScanLimit = 32;

class top_flights {
public:
    top_flights();
    void add(uint32_t flight, const schedule& s);
    void merge(const std::array<uint32_t, kTopSize>& flights, const schedule& s);
    int size() const { return size_; }
    uint32_t operator[](int i) const { return flights_[i]; }

private:
    std::array<uint32_t, kTopSize> flights_;
    int size_ = 0;
};

class flight_index {
public:
    void build(const schedule& s);

    std::pair<uint32_t, uint32_t> departure_slice(const schedule& s, int airport, int day) const;
    std::pair<uint32_t, uint32_t> connection_window(const schedule& s, uint32_t flight) const;
    std::pair<uint32_t, uint32_t> segment_window(const schedule& s, int from_airport, int to_airport,
                                                 int32_t lo, int32_t hi) const;
    void collect_best(const schedule& s, uint32_t l, uint32_t r, top_flights& out) const;

    uint32_t flight_at(uint32_t from_order_pos) const { return by_from_[from_order_pos]; }

private:
    std::vector<uint32_t> by_from_, from_begin_;
    std::vector<uint32_t> by_segment_, segment_begin_;
    std::vector<std::array<uint32_t, kTopSize>> tree_;
    uint32_t size_ = 0;
    int airport_count_ = 0;
};

}  // namespace stage1
