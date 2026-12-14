#include "schedule.hpp"

#include <cstring>
#include <fstream>
#include <stdexcept>

namespace stage1 {
namespace {

class binary_reader {
public:
    explicit binary_reader(const std::vector<char>& buffer) : pos_(buffer.data()) {}

    void expect_magic(const char* magic) {
        if (std::memcmp(pos_, magic, 4) != 0) throw std::runtime_error("bad magic");
        pos_ += 4;
    }
    uint32_t u32() { return read<uint32_t>(); }
    int32_t i32() { return read<int32_t>(); }
    uint16_t u16() { return read<uint16_t>(); }
    std::string text(std::size_t length) {
        std::string s(pos_, length);
        pos_ += length;
        return s;
    }
    void skip(std::size_t bytes) { pos_ += bytes; }

private:
    template <class T>
    T read() {
        T value;
        std::memcpy(&value, pos_, sizeof value);
        pos_ += sizeof value;
        return value;
    }
    const char* pos_;
};

}  // namespace

schedule schedule::load(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open " + path);
    std::vector<char> buffer((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>{});
    if (buffer.size() < 16) throw std::runtime_error("bad magic");

    binary_reader reader(buffer);
    reader.expect_magic("FLT1");
    schedule s;
    s.airport_count = (int)reader.u32();
    s.airline_count = (int)reader.u32();
    s.flight_count = reader.u32();
    for (int i = 0; i < s.airport_count; i++) s.airports.push_back(reader.text(3));
    reader.skip(2 * s.airline_count);
    s.dep.resize(s.flight_count);
    s.arr.resize(s.flight_count);
    s.price.resize(s.flight_count);
    s.from.resize(s.flight_count);
    s.to.resize(s.flight_count);
    for (uint32_t i = 0; i < s.flight_count; i++) {
        s.dep[i] = reader.i32();
        s.arr[i] = reader.i32();
        s.from[i] = reader.u16();
        s.to[i] = reader.u16();
        reader.skip(4);   // airline id and flight number, not needed here
        s.price[i] = reader.i32();
    }
    return s;
}

int schedule::airport_id(const std::string& code) const {
    for (int i = 0; i < airport_count; i++)
        if (airports[i] == code) return i;
    throw std::runtime_error("unknown airport " + code);
}

}  // namespace stage1
