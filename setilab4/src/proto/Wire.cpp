#include "proto/Wire.hpp"

namespace snakes::wire {

void Writer::varint(std::uint64_t v) {
    while (v >= 0x80) {
        buf_.push_back(static_cast<char>((v & 0x7F) | 0x80));
        v >>= 7;
    }
    buf_.push_back(static_cast<char>(v));
}

void Writer::tag(int field, int type) { varint((std::uint64_t(field) << 3) | std::uint64_t(type)); }

void Writer::int32(int field, std::int32_t v) {
    tag(field, kVarint);
    varint(static_cast<std::uint64_t>(static_cast<std::int64_t>(v)));
}

void Writer::sint32(int field, std::int32_t v) {
    tag(field, kVarint);
    varint((std::uint32_t(v) << 1) ^ std::uint32_t(v >> 31));
}

void Writer::int64(int field, std::int64_t v) {
    tag(field, kVarint);
    varint(static_cast<std::uint64_t>(v));
}

void Writer::uint32(int field, std::uint32_t v) {
    tag(field, kVarint);
    varint(v);
}

void Writer::boolean(int field, bool v) {
    tag(field, kVarint);
    varint(v ? 1 : 0);
}

void Writer::string(int field, const std::string& s) {
    tag(field, kLengthDelimited);
    varint(s.size());
    buf_.append(s);
}

void Writer::message(int field, const Writer& nested) {
    tag(field, kLengthDelimited);
    varint(nested.buf_.size());
    buf_.append(nested.buf_);
}

bool Reader::readVarint(std::uint64_t& out) {
    out = 0;
    for (int shift = 0; shift < 70; shift += 7) {
        if (pos_ >= data_.size()) return false;
        unsigned char b = static_cast<unsigned char>(data_[pos_++]);
        if (shift == 63 && b > 1) return false;  // переполнение 64 бит
        out |= std::uint64_t(b & 0x7F) << shift;
        if (!(b & 0x80)) return true;
    }
    return false;
}

bool Reader::next(Field& f) {
    if (!ok_ || pos_ >= data_.size()) return false;
    std::uint64_t key;
    if (!readVarint(key)) return ok_ = false;
    f.number = static_cast<int>(key >> 3);
    f.type = static_cast<int>(key & 7);
    if (f.number <= 0) return ok_ = false;
    switch (f.type) {
        case kVarint:
            if (!readVarint(f.varint)) return ok_ = false;
            return true;
        case kFixed64:
            if (data_.size() - pos_ < 8) return ok_ = false;
            pos_ += 8;
            return true;
        case kFixed32:
            if (data_.size() - pos_ < 4) return ok_ = false;
            pos_ += 4;
            return true;
        case kLengthDelimited: {
            std::uint64_t len;
            if (!readVarint(len)) return ok_ = false;
            if (len > data_.size() - pos_) return ok_ = false;
            f.bytes = data_.substr(pos_, static_cast<std::size_t>(len));
            pos_ += static_cast<std::size_t>(len);
            return true;
        }
        default:
            return ok_ = false;  // группы и неизвестные типы не поддерживаются
    }
}

}  // namespace snakes::wire
