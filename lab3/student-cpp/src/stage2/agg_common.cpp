#include "agg_common.hpp"

#include <unordered_map>

namespace stage2 {

int32_t key_result::price_of(int32_t flight_id) const {
    for (auto& [id, price] : prices)
        if (id == flight_id) return price;
    return -1;
}

search_plan::search_plan(const lab3::search& s) {
    std::unordered_map<lab3::price_key, int> index_of;
    for (auto& route : s.routes) {
        std::vector<int> row;
        row.reserve(route.flights.size());
        for (auto& flight : route.flights) {
            auto [it, inserted] = index_of.try_emplace(flight.key(), (int)keys_.size());
            if (inserted) keys_.push_back(it->first);
            row.push_back(it->second);
        }
        route_keys_.push_back(std::move(row));
    }
}

std::vector<lab3::answer::route_result> search_plan::build_results(
    const lab3::search& s, const std::vector<key_result>& results) const {
    std::vector<lab3::answer::route_result> out;
    out.reserve(s.routes.size());
    for (std::size_t i = 0; i < s.routes.size(); i++) {
        bool no_seats = false, all_answered = true;
        int64_t sum = 0;
        auto& flights = s.routes[i].flights;
        for (std::size_t j = 0; j < flights.size(); j++) {
            const key_result& key = results[route_keys_[i][j]];
            if (!key.answered) {
                all_answered = false;
                continue;
            }
            int32_t price = key.price_of(flights[j].id);
            if (price < 0) no_seats = true;
            else sum += price;
        }
        if (no_seats) out.push_back(lab3::answer::route_result::no_seats());
        else if (all_answered) out.push_back(lab3::answer::route_result::priced((int32_t)sum));
        else out.push_back(lab3::answer::route_result::unpriced());
    }
    return out;
}

}  // namespace stage2
