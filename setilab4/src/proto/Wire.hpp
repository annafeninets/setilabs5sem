#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace snakes::wire {

enum WireType { kVarint = 0, kFixed64 = 1, kLengthDelimited = 2, kFixed32 = 5 };

class Writer {
public:
    void varint(std::uint64_t v);
    void int32(int field, std::int32_t v);
    void sint32(int field, std::int32_t v);
    void int64(int field, std::int64_t v);
    void uint32(int field, std::uint32_t v);
    void boolean(int field, bool v);
    void string(int field, const std::string& s);
    void message(int field, const Writer& nested);
    const std::string& data() const { return buf_; }
    std::string take() { return std::move(buf_); }

private:
    void tag(int field, int type);
    std::string buf_;
};

struct Field {
    int number = 0;
    int type = 0;
    std::uint64_t varint = 0;
    std::string_view bytes;
};

class Reader {
public:
    explicit Reader(std::string_view data) : data_(data) {}
    bool next(Field& f);
    bool ok() const { return ok_; }

private:
    bool readVarint(std::uint64_t& out);
    std::string_view data_;
    std::size_t pos_ = 0;
    bool ok_ = true;
};

inline std::int32_t zigzagDecode32(std::uint64_t v) {
    std::uint32_t u = static_cast<std::uint32_t>(v);
    return static_cast<std::int32_t>((u >> 1) ^ (~(u & 1) + 1));
}
}