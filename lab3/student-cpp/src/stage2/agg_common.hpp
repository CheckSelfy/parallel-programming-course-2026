#pragma once
#include <utility>
#include <vector>

#include "aggregator.hpp"

namespace stage2 {

struct key_result {
    bool answered = false;                            
    std::vector<std::pair<int32_t, int32_t>> prices;  

    int32_t price_of(int32_t flight_id) const;
};

class search_plan {
public:
    explicit search_plan(const lab3::search& s);

    int key_count() const { return (int)keys_.size(); }
    const lab3::price_key& key(int index) const { return keys_[index]; }

    std::vector<lab3::answer::route_result> build_results(
        const lab3::search& s, const std::vector<key_result>& results) const;

private:
    std::vector<lab3::price_key> keys_;
    std::vector<std::vector<int>> route_keys_;
};

}  // namespace stage2
