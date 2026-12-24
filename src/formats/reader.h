#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace airxonix::formats {
using Bytes = std::span<const uint8_t>;

// Bounds-checked little-endian cursor. A read past the end returns zero and clears ok; later reads keep failing,
// so a parser may check once after a group of fields.
class Reader {
public:
    explicit Reader(Bytes data, size_t at = 0) : data_(data), pos_(at <= data.size() ? at : data.size()), ok_(at <= data.size()) {}

    template <class T> T read() {
        T value{};
        if (const Bytes raw = take(sizeof(T)); ok_) std::memcpy(&value, raw.data(), sizeof(T));
        return value;
    }
    Bytes take(size_t count) {
        if (!ok_ || count > data_.size() - pos_) { ok_ = false; return {}; }
        const Bytes out = data_.subspan(pos_, count);
        pos_ += count;
        return out;
    }
    void skip(size_t count) { take(count); }
    size_t position() const { return pos_; }
    size_t remaining() const { return data_.size() - pos_; }
    bool ok() const { return ok_; }

private:
    Bytes data_;
    size_t pos_;
    bool ok_;
};
} // namespace airxonix::formats
