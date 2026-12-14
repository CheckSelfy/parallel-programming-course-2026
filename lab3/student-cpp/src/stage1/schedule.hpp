// The flights of schedule.bin as flat columns (file format in the lab README).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace stage1 {

struct schedule {
    int airport_count = 0, airline_count = 0;
    uint32_t flight_count = 0;
    std::vector<int32_t> dep, arr, price;   // minutes from Dec 1 00:00, price in rubles
    std::vector<uint16_t> from, to;         // airport ids
    std::vector<std::string> airports;      // 3-letter codes, position = id

    static schedule load(const std::string& path);

    int airport_id(const std::string& code) const;

    // The order that matters among the third flights of one (first, second) pair:
    // cheaper first, then earlier arrival, then smaller flight id.
    bool best_first(uint32_t x, uint32_t y) const {
        if (price[x] != price[y]) return price[x] < price[y];
        if (arr[x] != arr[y]) return arr[x] < arr[y];
        return x < y;
    }
};

}  // namespace stage1
