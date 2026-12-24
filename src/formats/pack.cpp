#include "formats/pack.h"
#include <algorithm>
#include <bit>
#include <format>

namespace airxonix::formats {
namespace {
constexpr uint32_t kPictureHeader = 16, kUnnamed = 0xffffffff;

std::string name_of(uint32_t tag) {
    std::string s(4, '\0');
    for (int i = 0; i < 4; ++i) s[size_t(i)] = char(tag >> (24 - 8 * i));
    for (char& c : s) if (c < 0x20 || c > 0x7e) c = '?';
    return s;
}
template <class T> const T* find_name(const std::vector<T>& v, std::string_view name) {
    const auto it = std::ranges::find(v, name, &T::name);
    return it == v.end() ? nullptr : &*it;
}
} // namespace

const PackedPicture* PicturePack::find(std::string_view name) const { return find_name(entries, name); }
const Sound* SoundBank::find(std::string_view name) const { return find_name(entries, name); }

PicturePack read_picture_pack(Bytes file) {
    PicturePack p;
    size_t at = 0;
    while (p.entries.size() < kMaxPackEntries) {
        Reader r(file, at);
        const auto size = r.read<uint32_t>();
        if (!r.ok()) { p.error = std::format("the list ends at {} without an end mark", file.size()); break; }
        if (size == 0) { p.complete = true; at += 4; break; }
        const auto tag = r.read<uint32_t>(), width = r.read<uint32_t>(), height = r.read<uint32_t>();
        if (!r.ok()) { p.error = std::format("record {} at offset {} is cut off", p.entries.size(), at); break; }
        PackedPicture e;
        e.name = name_of(tag);
        const uint64_t bytes = uint64_t(width) * height * 2;
        if (width == 0 || height == 0 || width > 4096 || height > 4096 || bytes + kPictureHeader > size) {
            p.error = std::format("record {} ({}) at offset {}: {} x {} does not fit its size {}", p.entries.size(), e.name, at, width, height, size);
            break;
        }
        e.width = width; e.height = height; e.offset = r.position(); e.stored = size;
        e.pixels = r.take(size_t(bytes));
        if (!r.ok() || size > file.size() - at) { p.error = std::format("record {} ({}) at offset {} is cut off", p.entries.size(), e.name, at); break; }
        p.entries.push_back(std::move(e));
        at += size;
    }
    if (p.entries.size() == kMaxPackEntries) p.complete = true;
    p.used = at;
    return p;
}

Picture decode(const PackedPicture& e) {
    Picture out{int(e.width), int(e.height), std::vector<uint32_t>(size_t(e.width) * e.height)};
    static_assert(std::endian::native == std::endian::little);
    for (size_t i = 0; i < out.rgba.size() && 2 * i + 1 < e.pixels.size(); ++i) {
        const uint32_t c = e.pixels[2 * i] | uint32_t(e.pixels[2 * i + 1]) << 8;
        const uint32_t r = c >> 11, g = c >> 5 & 63, b = c & 31;
        out.rgba[i] = (r << 3 | r >> 2) | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2) << 16 | 0xff000000u;
    }
    return out;
}

SoundBank read_sound_bank(Bytes index, Bytes samples) {
    SoundBank b;
    Reader r(index);
    size_t at = 0; // every turn reads eight bytes, so a damaged list ends too
    while (b.entries.size() < kMaxPackEntries) {
        const auto tag = r.read<uint32_t>();
        if (!r.ok()) { b.error = std::format("the index ends at {} without an end mark", index.size()); break; }
        if (tag == 0) { b.complete = true; break; }
        const auto size = r.read<uint32_t>();
        if (!r.ok()) { b.error = std::format("index entry {} is cut off", b.entries.size()); break; }
        if (tag == kUnnamed) { at += size; continue; }
        Sound s{name_of(tag), at, size, false, {}};
        if (at <= samples.size() && size <= samples.size() - at) { s.present = true; s.samples = samples.subspan(at, size); }
        else if (b.error.empty()) b.error = std::format("sound {} ({}) needs bytes {} to {}, the sample file has {}", b.entries.size(), s.name, at, at + size, samples.size());
        at += size;
        b.entries.push_back(std::move(s));
    }
    if (b.entries.size() == kMaxPackEntries) b.complete = true;
    b.used = std::min(at, samples.size());
    b.index_used = r.position();
    return b;
}
} // namespace airxonix::formats
