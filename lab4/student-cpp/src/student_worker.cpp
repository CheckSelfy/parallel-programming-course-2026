#include "broker.hpp"

#include <charconv>
#include <thread>
#include <unordered_map>
#include <unordered_set>

using namespace std::chrono_literals;

namespace {

bool is_nonblank(const std::string& s) {
    return s.find_first_not_of(" \t\r\n\v\f") != std::string::npos;
}

struct Row {
    std::string order_id, category, status;
    std::int64_t amount = 0;
};

std::optional<Row> parse(const std::string& raw) {
    auto fields = split(raw, ',');
    if (fields.size() != 4) return {};
    Row row;
    row.order_id = fields[0];
    row.category = fields[1];
    if (!is_nonblank(row.order_id) || !is_nonblank(row.category)) return {};
    std::string_view num{fields[2]};
    if (num.empty() || num.find_first_not_of("0123456789") != std::string_view::npos) return {};
    if (std::from_chars(num.data(), num.data() + num.size(), row.amount).ec != std::errc{}) return {};
    row.status = fields[3];
    if (row.status != "PAID" && row.status != "PENDING" && row.status != "CANCELLED") return {};
    return row;
}

}  // namespace

int partition(const std::string& category, int partitions) {
    return static_cast<int>(std::hash<std::string>{}(category) % static_cast<unsigned>(partitions));
}

void map(const Chunk& chunk, int partitions, int level, Broker& broker) {
    if (level == 1) {
        for (const auto& raw : chunk.rows) {
            auto row = parse(raw);
            if (!row) {
                broker.dlq(raw);
                continue;
            }
            if (row->status == "PAID") {
                broker.append(partition(row->category, partitions), chunk.id + ":" + row->order_id,
                              row->category, row->amount);
            }
        }
    } else {
        std::unordered_map<std::string, std::int64_t> sums;
        for (const auto& raw : chunk.rows) {
            auto row = parse(raw);
            if (!row) {
                broker.dlq(raw);
                continue;
            }
            if (row->status == "PAID") sums[row->category] += row->amount;
        }
        for (const auto& [category, total] : sums) {
            broker.append(partition(category, partitions), chunk.id + ":" + category, category, total);
        }
    }
    broker.ack(chunk.tag);
}

void reduce(int partition_id, int level, Broker& broker) {
    std::unordered_map<std::string, std::int64_t> totals;
    std::unordered_set<std::string> seen;  
    int offset = broker.offset(partition_id);
    while (true) {
        auto batch = broker.read(partition_id, offset, 64);
        if (batch.state == State::WAIT) {
            std::this_thread::sleep_for(5ms);
            continue;
        }
        if (batch.state == State::END) break;
        for (const auto& rec : batch.records) {
            if (level >= 4) {
                if (!seen.insert(rec.key).second) continue;  
            }
            totals[rec.category] += rec.value;
        }
        offset = batch.records.back().offset + 1;
        broker.commit(partition_id, offset);
    }
    for (const auto& [category, total] : totals)
        if (total != 0) broker.result(partition_id, category, total);
}
