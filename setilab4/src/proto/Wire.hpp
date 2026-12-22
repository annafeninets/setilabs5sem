#pragma once
// Минимальная реализация формата protobuf (wire format). Внешняя библиотека protobuf не нужна:
// схема проекта мала, а свой кодек даёт полный контроль над размером пакета и проверкой полей.
#include <cstdint>
#include <string>
#include <string_view>

namespace snakes::wire {

enum WireType { kVarint = 0, kFixed64 = 1, kLengthDelimited = 2, kFixed32 = 5 };

class Writer {
public:
    void varint(std::uint64_t v);
    void int32(int field, std::int32_t v);   // отрицательные кодируются 10 байтами, как в protobuf
    void sint32(int field, std::int32_t v);  // zigzag
    void int64(int field, std::int64_t v);
    void uint32(int field, std::uint32_t v);
    void boolean(int field, bool v);
    void string(int field, const std::string& s);
    void message(int field, const Writer& nested);  // вложенное сообщение (length-delimited)
    const std::string& data() const { return buf_; }
    std::string take() { return std::move(buf_); }

private:
    void tag(int field, int type);
    std::string buf_;
};

struct Field {
    int number = 0;
    int type = 0;
    std::uint64_t varint = 0;  // для kVarint
    std::string_view bytes;    // для kLengthDelimited
};

// Последовательный разбор полей. Неизвестные поля вызывающий просто пропускает.
class Reader {
public:
    explicit Reader(std::string_view data) : data_(data) {}
    // false: данные закончились или формат нарушен (проверяйте ok()).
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

}  // namespace snakes::wire
