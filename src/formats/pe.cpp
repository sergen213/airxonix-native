#include "formats/pe.h"
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <format>

namespace airxonix::formats {
namespace {
constexpr size_t kMaxResources = 4096;

std::string type_name(uint32_t id) {
    switch (id) {
    case 1: return "CURSOR"; case 2: return "BITMAP"; case 3: return "ICON"; case 4: return "MENU"; case 5: return "DIALOG";
    case 6: return "STRING"; case 9: return "ACCELERATOR"; case 10: return "RCDATA"; case 12: return "GROUP_CURSOR";
    case 14: return "GROUP_ICON"; case 16: return "VERSION"; case 24: return "MANIFEST";
    default: return std::format("#{}", id);
    }
}
std::string text_at(Bytes file, size_t at, size_t limit) {
    std::string s;
    for (; at < file.size() && s.size() < limit && file[at]; ++at) s += std::isprint(file[at]) ? char(file[at]) : '?';
    return s;
}

class ResourceWalk {
public:
    ResourceWalk(PeImage& image, uint32_t rva, uint32_t size) : image_(image) {
        const auto root = offset_of(image, rva);
        if (!root || *root >= image.file.size()) { image.problems.emplace_back("the resource directory lies outside the file"); return; }
        root_ = *root;
        tree_ = image.file.subspan(root_, std::min<size_t>(size, image.file.size() - root_));
        std::string path[2];
        directory(0, 0, path);
    }
    static std::optional<size_t> offset_of(const PeImage& image, uint32_t rva) {
        for (const auto& s : image.sections) {
            const uint32_t start = s.address - image.base;
            if (rva >= start && rva - start < s.size) return s.offset + (rva - start);
        }
        return std::nullopt;
    }

private:
    std::string entry_name(uint32_t id, int depth) {
        if (!(id & 0x80000000u)) return depth == 0 ? type_name(id) : std::format("#{}", id);
        Reader r(tree_, id & 0x7fffffffu);
        std::string s;
        for (int n = std::min<int>(r.read<uint16_t>(), 256); n-- > 0 && r.ok();) {
            const auto c = r.read<uint16_t>();
            s += c >= 0x20 && c < 0x7f ? char(c) : '?';
        }
        if (!r.ok()) image_.problems.emplace_back("a resource name is cut off");
        return s;
    }
    void directory(uint32_t at, int depth, std::string (&path)[2]) {
        Reader r(tree_, at);
        r.skip(12);
        const uint32_t count = uint32_t(r.read<uint16_t>()) + r.read<uint16_t>();
        for (uint32_t i = 0; i < count; ++i) {
            const auto id = r.read<uint32_t>(), target = r.read<uint32_t>();
            if (!r.ok()) { image_.problems.emplace_back("the resource directory is cut off"); return; }
            if (image_.resources.size() >= kMaxResources) return;
            if (depth < 2) path[depth] = entry_name(id, depth);
            if (target & 0x80000000u) {
                if (depth < 2) directory(target & 0x7fffffffu, depth + 1, path); // deeper levels do not exist in valid files
                continue;
            }
            Reader leaf(tree_, target);
            const auto rva = leaf.read<uint32_t>(), size = leaf.read<uint32_t>();
            PeResource res{path[0], path[1], id, 0, size, {}};
            const auto offset = leaf.ok() ? offset_of(image_, rva) : std::nullopt;
            if (offset && *offset <= image_.file.size() && size <= image_.file.size() - *offset) {
                res.offset = *offset;
                res.data = image_.file.subspan(*offset, size);
            } else image_.problems.push_back(std::format("resource {} {} is not completely in the file", res.type, res.name));
            image_.resources.push_back(std::move(res));
        }
    }
    PeImage& image_;
    size_t root_ = 0;
    Bytes tree_;
};
} // namespace

Bytes PeImage::at_address(uint32_t address, size_t size) const {
    for (const auto& s : sections) {
        if (address < s.address || address - s.address >= s.size) continue;
        const size_t at = s.offset + (address - s.address), left = s.size - (address - s.address);
        return size <= left && at <= file.size() && size <= file.size() - at ? file.subspan(at, size) : Bytes{};
    }
    return {};
}
const PeResource* PeImage::find(std::string_view type, std::string_view name) const {
    const auto it = std::ranges::find_if(resources, [&](const PeResource& r) { return r.type == type && r.name == name; });
    return it == resources.end() ? nullptr : &*it;
}

std::optional<PeImage> read_pe(Bytes file, std::string& error) {
    PeImage image;
    image.file = file;
    Reader dos(file);
    const auto mz = dos.read<uint16_t>();
    Reader r(file, Reader(file, 0x3c).read<uint32_t>());
    if (mz != 0x5a4d || r.read<uint32_t>() != 0x4550 || !r.ok()) { error = "not a Windows executable"; return std::nullopt; }
    const auto machine = r.read<uint16_t>(), section_count = r.read<uint16_t>();
    image.timestamp = r.read<uint32_t>();
    r.skip(8);
    const auto optional_size = r.read<uint16_t>(), flags = r.read<uint16_t>();
    const size_t optional = r.position();
    if (!r.ok() || machine != 0x14c || Reader(file, optional).read<uint16_t>() != 0x10b) { error = "not a 32-bit x86 executable"; return std::nullopt; }
    image.dll = flags & 0x2000;
    image.base = Reader(file, optional + 28).read<uint32_t>();
    image.image_size = Reader(file, optional + 56).read<uint32_t>();
    const auto directories = Reader(file, optional + 92).read<uint32_t>();

    Reader s(file, optional + optional_size);
    for (uint32_t i = 0; i < std::min<uint32_t>(section_count, 96); ++i) {
        const Bytes name = s.take(8);
        PeSection section;
        section.virtual_size = s.read<uint32_t>();
        section.address = image.base + s.read<uint32_t>();
        section.size = s.read<uint32_t>();
        section.offset = s.read<uint32_t>();
        s.skip(16);
        if (!s.ok()) { error = "the section table is cut off"; return std::nullopt; }
        section.name = text_at(name, 0, 8);
        if (section.offset > file.size() || section.size > file.size() - section.offset) image.problems.push_back(std::format("section {} is not completely in the file", section.name));
        image.sections.push_back(std::move(section));
    }
    if (directories > 1) {
        Reader d(file, optional + 96 + 8);
        const auto rva = d.read<uint32_t>();
        if (const auto at = d.ok() && rva ? ResourceWalk::offset_of(image, rva) : std::nullopt) {
            for (size_t i = 0; i < 256; ++i) {
                Reader e(file, *at + 20 * i);
                e.skip(12);
                const auto name = e.read<uint32_t>();
                if (!e.ok() || !name) break;
                if (const auto text = ResourceWalk::offset_of(image, name)) image.imports.push_back(text_at(file, *text, 64));
            }
        }
    }
    if (directories > 2) {
        Reader d(file, optional + 96 + 16);
        const auto rva = d.read<uint32_t>(), size = d.read<uint32_t>();
        if (d.ok() && rva) ResourceWalk(image, rva, size);
    }
    return image;
}

std::optional<Picture> decode_dib(Bytes dib, bool icon, std::string& error) {
    Reader r(dib);
    const auto header = r.read<uint32_t>();
    const auto width = r.read<int32_t>();
    auto height = r.read<int32_t>();
    r.skip(2);
    const auto bits = r.read<uint16_t>();
    const auto compression = r.read<uint32_t>();
    r.skip(12);
    auto colours = r.read<uint32_t>();
    if (!r.ok() || header < 40 || header > dib.size()) { error = "not a bitmap"; return std::nullopt; }
    const bool top_down = height < 0;
    if (height < -8192 || height > 8192 || width <= 0 || width > 8192) { error = "unusable bitmap size"; return std::nullopt; }
    height = std::abs(height);
    if (icon) height /= 2;
    if (height == 0) { error = "unusable bitmap size"; return std::nullopt; }
    if (compression != 0 || (bits != 1 && bits != 4 && bits != 8 && bits != 24 && bits != 32)) {
        error = std::format("bitmap with {} bits and compression {} is not supported", bits, compression);
        return std::nullopt;
    }
    if (bits <= 8 && (colours == 0 || colours > (1u << bits))) colours = 1u << bits;
    if (bits > 8) colours = 0;
    Reader body(dib, header);
    const Bytes palette = body.take(size_t(colours) * 4);
    const size_t stride = (size_t(width) * bits + 31) / 32 * 4, mask_stride = (size_t(width) + 31) / 32 * 4;
    const Bytes rows = body.take(stride * size_t(height));
    if (!body.ok()) { error = "the bitmap is cut off"; return std::nullopt; }
    const Bytes mask = icon ? body.take(mask_stride * size_t(height)) : Bytes{};

    Picture out{width, height, std::vector<uint32_t>(size_t(width) * size_t(height))};
    for (int y = 0; y < height; ++y) {
        const size_t source = size_t(top_down ? y : height - 1 - y);
        const uint8_t* row = rows.data() + stride * source;
        for (int x = 0; x < width; ++x) {
            const uint8_t* bgr;
            if (bits >= 24) bgr = row + size_t(x) * bits / 8;
            else {
                const uint32_t index = row[size_t(x) * bits / 8] >> (8 - bits - x * bits % 8) & ((1u << bits) - 1);
                if (index >= colours) continue;
                bgr = palette.data() + 4 * index;
            }
            const bool clear = !mask.empty() && (mask[mask_stride * source + size_t(x) / 8] >> (7 - x % 8) & 1);
            out.rgba[size_t(y) * size_t(width) + size_t(x)] = bgr[2] | uint32_t(bgr[1]) << 8 | uint32_t(bgr[0]) << 16 | (clear ? 0u : 0xff000000u);
        }
    }
    return out;
}

std::optional<Wave> read_wave(Bytes riff, std::string& error) {
    Reader r(riff);
    const auto magic = r.read<uint32_t>();
    r.skip(4);
    if (magic != 0x46464952 || r.read<uint32_t>() != 0x45564157 || !r.ok()) { error = "not a RIFF wave"; return std::nullopt; }
    Wave w;
    while (r.remaining() >= 8) {
        const auto id = r.read<uint32_t>(), size = r.read<uint32_t>();
        const Bytes chunk = r.take(size);
        if (!r.ok()) { error = "a chunk of the wave is cut off"; return std::nullopt; }
        if (id == 0x20746d66) { // "fmt "
            Reader f(chunk);
            const auto format = f.read<uint16_t>();
            w.channels = f.read<uint16_t>(); w.rate = f.read<uint32_t>(); f.skip(6); w.bits = f.read<uint16_t>();
            if (!f.ok() || format != 1) { error = "only uncompressed waves are supported"; return std::nullopt; }
        } else if (id == 0x61746164) w.samples = chunk; // "data"
        if (size & 1 && r.remaining()) r.skip(1);
    }
    if (!w.rate || !w.channels || (w.bits != 8 && w.bits != 16) || !w.samples.data()) { error = "the wave has no usable format or samples"; return std::nullopt; }
    return w;
}
} // namespace airxonix::formats
