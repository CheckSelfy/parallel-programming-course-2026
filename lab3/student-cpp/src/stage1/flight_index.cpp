#include "flight_index.hpp"

#include <algorithm>

namespace stage1 {
namespace {

uint32_t lower_bound_dep(const std::vector<uint32_t>& order, const std::vector<int32_t>& dep,
                         uint32_t lo, uint32_t hi, int32_t v) {
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if (dep[order[mid]] < v) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

uint32_t upper_bound_dep(const std::vector<uint32_t>& order, const std::vector<int32_t>& dep,
                         uint32_t lo, uint32_t hi, int32_t v) {
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if (dep[order[mid]] <= v) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

std::pair<std::vector<uint32_t>, std::vector<uint32_t>> counting_order(const schedule& s,
                                                                       bool by_segment) {
    int bucket_count = by_segment ? s.airport_count * s.airport_count : s.airport_count;
    auto bucket = [&](uint32_t i) {
        return by_segment ? s.from[i] * s.airport_count + s.to[i] : (int)s.from[i];
    };
    std::vector<uint32_t> begin(bucket_count + 1, 0), order(s.flight_count);
    for (uint32_t i = 0; i < s.flight_count; i++) begin[bucket(i) + 1]++;
    for (int b = 0; b < bucket_count; b++) begin[b + 1] += begin[b];
    std::vector<uint32_t> next(begin.begin(), begin.end() - 1);
    for (uint32_t i = 0; i < s.flight_count; i++) order[next[bucket(i)]++] = i;
    for (int b = 0; b < bucket_count; b++)
        std::sort(order.begin() + begin[b], order.begin() + begin[b + 1],
                  [&](uint32_t x, uint32_t y) { return s.dep[x] < s.dep[y]; });
    return {std::move(order), std::move(begin)};
}

void merge_top_flights(const std::array<uint32_t, kTopSize>& a, const std::array<uint32_t, kTopSize>& b,
                       std::array<uint32_t, kTopSize>& out, const schedule& s) {
    int i = 0, j = 0;
    for (int k = 0; k < kTopSize; k++) {
        uint32_t x = a[i], y = b[j];
        if (y == kNoFlight || (x != kNoFlight && s.best_first(x, y))) {
            out[k] = x;
            if (x != kNoFlight) i++;
        } else {
            out[k] = y;
            j++;
        }
    }
}

}  // namespace

top_flights::top_flights() { flights_.fill(kNoFlight); }

void top_flights::add(uint32_t flight, const schedule& s) {
    if (size_ == kTopSize && !s.best_first(flight, flights_[kTopSize - 1])) return;
    int j = size_ < kTopSize ? size_++ : kTopSize - 1;
    while (j > 0 && s.best_first(flight, flights_[j - 1])) {
        flights_[j] = flights_[j - 1];
        j--;
    }
    flights_[j] = flight;
}

void top_flights::merge(const std::array<uint32_t, kTopSize>& flights, const schedule& s) {
    for (int k = 0; k < kTopSize && flights[k] != kNoFlight; k++) add(flights[k], s);
}

void flight_index::build(const schedule& s) {
    size_ = s.flight_count;
    airport_count_ = s.airport_count;
    std::tie(by_from_, from_begin_) = counting_order(s, false);
    std::tie(by_segment_, segment_begin_) = counting_order(s, true);
    std::array<uint32_t, kTopSize> empty;
    empty.fill(kNoFlight);
    tree_.assign(2 * size_, empty);
    for (uint32_t i = 0; i < size_; i++) tree_[size_ + i][0] = by_segment_[i];
    for (uint32_t i = size_; i-- > 1;) merge_top_flights(tree_[2 * i], tree_[2 * i + 1], tree_[i], s);
}

std::pair<uint32_t, uint32_t> flight_index::departure_slice(const schedule& s, int airport,
                                                            int day) const {
    uint32_t lo = from_begin_[airport], hi = from_begin_[airport + 1];
    uint32_t first = lower_bound_dep(by_from_, s.dep, lo, hi, day * 1440);
    uint32_t second = upper_bound_dep(by_from_, s.dep, first, hi, day * 1440 + 1439);
    return {first, second};
}

std::pair<uint32_t, uint32_t> flight_index::connection_window(const schedule& s, uint32_t flight) const {
    uint32_t lo = from_begin_[s.to[flight]], hi = from_begin_[s.to[flight] + 1];
    uint32_t first = lower_bound_dep(by_from_, s.dep, lo, hi, s.arr[flight] + 60);
    uint32_t second = upper_bound_dep(by_from_, s.dep, first, hi, s.arr[flight] + 360);
    return {first, second};
}

std::pair<uint32_t, uint32_t> flight_index::segment_window(const schedule& s, int from_airport,
                                                           int to_airport, int32_t lo, int32_t hi) const {
    int segment = from_airport * airport_count_ + to_airport;
    uint32_t b0 = segment_begin_[segment], b1 = segment_begin_[segment + 1];
    uint32_t first = lower_bound_dep(by_segment_, s.dep, b0, b1, lo);
    uint32_t second = upper_bound_dep(by_segment_, s.dep, first, b1, hi);
    return {first, second};
}

void flight_index::collect_best(const schedule& s, uint32_t l, uint32_t r, top_flights& out) const {
    if (r - l <= kDirectScanLimit) {
        for (uint32_t i = l; i < r; i++) out.add(by_segment_[i], s);
        return;
    }
    for (l += size_, r += size_; l < r; l >>= 1, r >>= 1) {
        if (l & 1) out.merge(tree_[l++], s);
        if (r & 1) out.merge(tree_[--r], s);
    }
}

}  // namespace stage1
