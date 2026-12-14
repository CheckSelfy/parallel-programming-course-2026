// Lab 3, stage 1: for each query FROM TO D find all routes of 1-3 flights (0-2 transfers) leaving
// FROM on day D, count them and print the 10 cheapest.
//
//   ./out/stage1 [--impl sequential|static|pool] [--threads N] [--chunk K] [--only 1,2] [--stats]
//                [--schedule path] [--queries path]
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include "versions.hpp"

namespace {

void print_query(std::ostream& out, int number, const stage1::query& q, const stage1::query_result& r) {
    char head[128];
    std::snprintf(head, sizeof head, "Q%d %s %s %d count=%llu ms=%d", number, q.from.c_str(),
                  q.to.c_str(), q.day, (unsigned long long)r.route_count, (int)r.ms);
    out << head << "\n";
    for (int i = 0; i < r.best.size(); i++) {
        const stage1::route_candidate& c = r.best[i];
        out << "  " << c.price << " " << c.duration << " ";
        for (int k = 0; k < c.flight_count; k++) out << (k ? "-" : "") << c.flight_ids[k];
        out << "\n";
    }
}

void print_stats(int number, const std::string& impl, int thread_count, uint32_t chunk,
                 const stage1::query_result& r) {
    std::cerr << "Q" << number << " impl=" << impl << " threads=" << thread_count << " chunk=" << chunk
              << " ms=" << r.ms << "\n";
    for (size_t t = 0; t < r.threads.size(); t++) {
        const stage1::thread_stats& s = r.threads[t];
        std::cerr << "  thread " << t << ": busy_ms=" << s.busy_ms << " f1=" << s.first_flights
                  << " f2=" << s.second_flights << " routes=" << s.routes << "\n";
    }
}

std::vector<int> parse_list(const std::string& text) {
    std::vector<int> values;
    for (size_t p = 0; p < text.size();) {
        size_t comma = text.find(',', p);
        if (comma == std::string::npos) comma = text.size();
        values.push_back(std::stoi(text.substr(p, comma - p)));
        p = comma + 1;
    }
    return values;
}

}  // namespace

int main(int argc, char** argv) {
    std::string schedule_path = "../data/schedule.bin", queries_path = "../data/queries.txt";
    std::string impl = "sequential", only;
    int thread_count = (int)std::thread::hardware_concurrency();
    uint32_t chunk = 64;
    bool stats = false;
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        auto next = [&](const char* fallback = "") -> std::string { return i + 1 < argc ? argv[++i] : fallback; };
        if (arg == "--schedule") schedule_path = next();
        else if (arg == "--queries") queries_path = next();
        else if (arg == "--impl") impl = next();
        else if (arg == "--threads") thread_count = std::stoi(next("1"));
        else if (arg == "--chunk") chunk = (uint32_t)std::stoul(next("64"));
        else if (arg == "--only") only = next();
        else if (arg == "--stats") stats = true;
        else {
            std::cerr << "unknown arg " << arg << "\n";
            return 2;
        }
    }
    if (thread_count < 1) thread_count = 1;
    if (chunk < 1) chunk = 1;
    if (impl == "seq") impl = "sequential";   // accepted for compatibility with older scripts

    auto started = std::chrono::steady_clock::now();
    stage1::schedule schedule = stage1::schedule::load(schedule_path);
    stage1::flight_index index;
    index.build(schedule);
    std::cerr << "loaded " << schedule.flight_count << " flights, " << schedule.airport_count
              << " airports in "
              << std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count()
              << " s\n";

    std::vector<stage1::query> queries;
    {
        std::ifstream in(queries_path);
        if (!in) {
            std::cerr << "cannot open " << queries_path << "\n";
            return 2;
        }
        stage1::query q;
        while (in >> q.from >> q.to >> q.day) queries.push_back(q);
    }
    std::vector<int> wanted = parse_list(only);
    auto selected = [&](int number) {
        return wanted.empty() || std::find(wanted.begin(), wanted.end(), number) != wanted.end();
    };

    for (int i = 0; i < (int)queries.size(); i++) {
        int number = i + 1;
        if (!selected(number)) continue;
        int from_airport = schedule.airport_id(queries[i].from);
        int to_airport = schedule.airport_id(queries[i].to);
        stage1::query_result result;
        if (impl == "sequential")
            result = stage1::run_sequential(schedule, index, queries[i], from_airport, to_airport);
        else if (impl == "static")
            result = stage1::run_static_split(schedule, index, queries[i], from_airport, to_airport,
                                              thread_count);
        else if (impl == "pool")
            result = stage1::run_dynamic_pool(schedule, index, queries[i], from_airport, to_airport,
                                              thread_count, chunk);
        else {
            std::cerr << "unknown impl " << impl << "\n";
            return 2;
        }
        print_query(std::cout, number, queries[i], result);
        if (stats) print_stats(number, impl, thread_count, chunk, result);
    }
    return 0;
}
