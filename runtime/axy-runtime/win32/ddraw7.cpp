// DirectDraw 7 and Direct3D 7 as the D3DX 7 library inside Proton games uses them: a 16-bit flip chain, managed 565
// textures filled through system-memory surfaces, one dynamic vertex buffer of pre-transformed vertices. Nothing is
// drawn here; draws go to gfx::Recorder and a flip publishes the frame.
#include "gfx/recorder.h"
#include "guest/snapshot.h"
#include "win32/internal.h"
#include "win32/render_state.h"
#include <algorithm>
#include <array>
#include <bit>
#include <utility>
#include <memory>
#include <vector>

namespace axy::win32 {
namespace {
constexpr uint32_t DD_OK = 0, DDERR_UNSUPPORTED = 0x80004001, DDERR_INVALIDPARAMS = 0x80070057, E_NOINTERFACE = 0x80004002, DDERR_NOTFOUND = 0x887600ff;
struct WinRect { int32_t left, top, right, bottom; };
struct PixelFormat { uint32_t size, flags, fourcc, bits, r, g, b, a; };
struct Desc { // DDSURFACEDESC2
    uint32_t size, flags, height, width, pitch, back_buffers, mips, alpha_depth, reserved;
    addr surface;
    uint32_t keys[8];
    PixelFormat pf;
    uint32_t caps, caps2, caps3, caps4, stage;
};
static_assert(sizeof(Desc) == 0x7c && offsetof(Desc, pf) == 0x48 && offsetof(Desc, caps) == 0x68);
enum : uint32_t { DDSD_CAPS = 1, DDSD_HEIGHT = 2, DDSD_WIDTH = 4, DDSD_PITCH = 8, DDSD_BACKBUFFERCOUNT = 0x20, DDSD_LPSURFACE = 0x800, DDSD_PIXELFORMAT = 0x1000, DDSD_MIPMAPCOUNT = 0x20000, DDSD_TEXTURESTAGE = 0x100000,
    DDSCAPS_BACKBUFFER = 4, DDSCAPS_COMPLEX = 8, DDSCAPS_FLIP = 0x10, DDSCAPS_FRONTBUFFER = 0x20, DDSCAPS_PRIMARY = 0x200, DDSCAPS_TEXTURE = 0x1000, DDSCAPS_3DDEVICE = 0x2000, DDSCAPS_VIDEO = 0x4000, DDSCAPS_ZBUFFER = 0x20000, DDSCAPS_MIPMAP = 0x400000 };

constexpr PixelFormat k565{32, 0x40, 0, 16, 0xf800, 0x07e0, 0x001f, 0};
constexpr PixelFormat k4444{32, 0x41, 0, 16, 0x0f00, 0x00f0, 0x000f, 0xf000};
constexpr PixelFormat k1555{32, 0x41, 0, 16, 0x7c00, 0x03e0, 0x001f, 0x8000};
constexpr PixelFormat k555{32, 0x40, 0, 16, 0x7c00, 0x03e0, 0x001f, 0};
constexpr PixelFormat k8888{32, 0x41, 0, 32, 0xff0000, 0xff00, 0xff, 0xff000000};
constexpr PixelFormat kZ16{32, 0x400, 0, 16, 0, 0xffff, 0, 0};

struct Surface {
    addr object = 0, pixels = 0, next = 0; // next: attached mip level or back buffer
    int w = 0, h = 0, pitch = 0;
    PixelFormat pf = k565;
    uint32_t caps = 0, caps2 = 0, stage = 0, mips = 0;
    addr depth = 0;
    bool primary = false;
    uint32_t id = 0;
    uint64_t version = 1;
    std::shared_ptr<const std::vector<uint32_t>> converted;
    uint64_t converted_version = 0;
    std::vector<std::pair<std::array<uint32_t, 4>, std::vector<uint8_t>>> private_data;
};
addr g_dd_vt = 0, g_d3d_vt = 0, g_dev_vt = 0, g_surface_vt = 0, g_vb_vt = 0, g_clipper_vt = 0;
uint32_t g_next_surface = 1;
uint64_t g_texture_epoch = 0;
addr g_dd = 0, g_d3d = 0;

Surface& surface(ComObject* o) { return *reinterpret_cast<Surface*>(o->host); }
Surface* surface_at(addr a) { return a ? &surface(ptr<ComObject>(a)) : nullptr; }
uint32_t add_ref(ComObject* o) { return ++o->refs; }
uint32_t plain_release(ComObject* o) { if (--o->refs) return o->refs; guest::free(to_guest(o)); return 0; }
size_t surface_bytes(const Surface& s) { return size_t(s.pitch) * size_t(s.h) + 64; }

// ---- pixels ------------------------------------------------------------------------------------------
struct Channel { int shift = 0, bits = 0; };
Channel channel(uint32_t mask) { if (!mask) return {}; const int s = std::countr_zero(mask); return {s, std::popcount(mask >> s)}; }
uint32_t widen(uint32_t pixel, Channel c, uint32_t none) {
    if (!c.bits) return none;
    const uint32_t max = (1u << c.bits) - 1, v = (pixel >> c.shift) & max;
    return (v * 255 + max / 2) / max;
}
const std::shared_ptr<const std::vector<uint32_t>>& convert(Surface& s) {
    if (s.converted && s.converted_version == s.version + (g_texture_epoch << 32)) return s.converted;
    auto out = std::make_shared<std::vector<uint32_t>>(size_t(s.w) * size_t(s.h));
    const Channel r = channel(s.pf.r), g = channel(s.pf.g), b = channel(s.pf.b), a = channel(s.pf.flags & 1 ? s.pf.a : 0);
    for (int y = 0; y < s.h; ++y) {
        const uint8_t* row = ptr<uint8_t>(s.pixels) + y * s.pitch;
        for (int x = 0; x < s.w; ++x) {
            uint32_t p = 0;
            if (s.pf.bits == 32) std::memcpy(&p, row + x * 4, 4); else { uint16_t v; std::memcpy(&v, row + x * 2, 2); p = v; }
            (*out)[size_t(y) * size_t(s.w) + size_t(x)] = widen(p, r, 0) | widen(p, g, 0) << 8 | widen(p, b, 0) << 16 | widen(p, a, 255) << 24;
        }
    }
    s.converted = std::move(out);
    s.converted_version = s.version + (g_texture_epoch << 32);
    return s.converted;
}

// ---- surfaces ----------------------------------------------------------------------------------------
addr new_surface(int w, int h, const PixelFormat& pf, uint32_t caps, uint32_t caps2) {
    auto* s = new Surface;
    s->w = w; s->h = h; s->pf = pf; s->caps = caps; s->caps2 = caps2;
    s->pitch = (w * int(pf.bits) / 8 + 7) & ~7;
    s->primary = caps & DDSCAPS_PRIMARY;
    s->id = g_next_surface++;
    s->pixels = alloc(surface_bytes(*s));
    return s->object = make_com_object(g_surface_vt, s);
}
uint32_t s_Release(ComObject* o) {
    if (--o->refs) return o->refs;
    auto* s = &surface(o);
    if (s->next) s_Release(ptr<ComObject>(s->next));
    if (s->depth) s_Release(ptr<ComObject>(s->depth));
    guest::free(s->pixels);
    delete s;
    guest::free(to_guest(o));
    return 0;
}
void fill_desc(const Surface& s, Desc* d) {
    const uint32_t size = d->size;
    std::memset(d, 0, sizeof *d);
    d->size = size;
    d->flags = DDSD_CAPS | DDSD_HEIGHT | DDSD_WIDTH | DDSD_PITCH | DDSD_PIXELFORMAT | (s.mips ? uint32_t(DDSD_MIPMAPCOUNT) : 0u);
    d->height = uint32_t(s.h); d->width = uint32_t(s.w); d->pitch = uint32_t(s.pitch);
    d->mips = s.mips; d->pf = s.pf; d->caps = s.caps; d->caps2 = s.caps2; d->stage = s.stage;
}
void publish() {
    static uint64_t tick = 0;                                          // counts presentations; never goes back
    {
        auto f = gfx::recorder().finish();
        f->tick = ++tick;
        f->step_ms = time_step();
        if (f->step_ms) advance_time(f->step_ms);
        g_host->present(std::move(f));
    }
    g_host->between_steps();
}
WinRect whole(const Surface& s) { return {0, 0, s.w, s.h}; }

uint32_t s_Blt(ComObject* self, const WinRect* dst, ComObject* src, const WinRect* from, uint32_t flags, const uint32_t* fx) {
    Surface& d = surface(self);
    WinRect to = dst ? *dst : whole(d);
    if (d.primary) { publish(); return DD_OK; }                       // windowed present
    to = {std::max(to.left, 0), std::max(to.top, 0), std::min(to.right, d.w), std::min(to.bottom, d.h)};
    if (to.left >= to.right || to.top >= to.bottom) return DD_OK;
    const int bpp = int(d.pf.bits) / 8;
    ++d.version;
    if (flags & 0x400) {                                              // DDBLT_COLORFILL
        const uint32_t c = fx[20];
        for (int y = to.top; y < to.bottom; ++y)
            for (int x = to.left; x < to.right; ++x) std::memcpy(ptr<uint8_t>(d.pixels) + y * d.pitch + x * bpp, &c, size_t(bpp));
        return DD_OK;
    }
    if (flags & 0x02000000) return DD_OK;                             // DDBLT_DEPTHFILL
    if (!src) return DD_OK;
    const Surface& s = surface(src);
    const WinRect r = from ? *from : whole(s);
    if (s.pf.bits != d.pf.bits || r.right <= r.left || r.bottom <= r.top) return DDERR_UNSUPPORTED;
    const WinRect full = dst ? *dst : whole(d);
    const int dw = full.right - full.left, dh = full.bottom - full.top, sw = r.right - r.left, sh = r.bottom - r.top;
    for (int y = to.top; y < to.bottom; ++y) {
        const int sy = r.top + (y - full.top) * sh / dh;
        if (sy < 0 || sy >= s.h) continue;
        for (int x = to.left; x < to.right; ++x) {
            const int sx = r.left + (x - full.left) * sw / dw;
            if (sx < 0 || sx >= s.w) continue;
            std::memcpy(ptr<uint8_t>(d.pixels) + y * d.pitch + x * bpp, ptr<uint8_t>(s.pixels) + sy * s.pitch + sx * bpp, size_t(bpp));
        }
    }
    return DD_OK;
}
uint32_t s_BltFast(ComObject* self, uint32_t x, uint32_t y, ComObject* src, const WinRect* from, uint32_t) {
    if (!src) return DDERR_INVALIDPARAMS;
    const WinRect r = from ? *from : whole(surface(src));
    const WinRect to{int(x), int(y), int(x) + r.right - r.left, int(y) + r.bottom - r.top};
    return s_Blt(self, &to, src, &r, 0, nullptr);
}
uint32_t s_Flip(ComObject*, ComObject*, uint32_t) { publish(); return DD_OK; }
uint32_t s_AddAttachedSurface(ComObject* self, ComObject* other) {
    Surface& s = surface(self);
    if (!other) return DDERR_INVALIDPARAMS;
    if (surface(other).caps & DDSCAPS_ZBUFFER) { ++other->refs; s.depth = to_guest(other); }
    return DD_OK;
}
uint32_t s_GetAttachedSurface(ComObject* self, const uint32_t* caps, addr* out) {
    Surface& s = surface(self);
    *out = caps[0] & DDSCAPS_ZBUFFER ? s.depth : s.next;
    if (!*out) return DDERR_NOTFOUND;
    add_ref(ptr<ComObject>(*out));
    return DD_OK;
}
uint32_t s_EnumAttachedSurfaces(ComObject* self, uint32_t context, addr callback) {
    for (const addr a : {surface(self).next, surface(self).depth}) {
        if (!a) continue;
        const addr d = alloc(sizeof(Desc));
        ref<Desc>(d).size = sizeof(Desc);
        fill_desc(*surface_at(a), ptr<Desc>(d));
        add_ref(ptr<ComObject>(a));
        const uint32_t go_on = call(callback, {a, d, context});
        guest::free(d);
        if (!go_on) break;
    }
    return DD_OK;
}
uint32_t s_DeleteAttachedSurface(ComObject* self, uint32_t, ComObject* other) {
    Surface& s = surface(self);
    for (addr* slot : {&s.next, &s.depth}) if (*slot && (!other || *slot == to_guest(other))) { s_Release(ptr<ComObject>(std::exchange(*slot, 0))); if (other) return DD_OK; }
    return other ? 0x88760014 : DD_OK;                                // DDERR_CANNOTDETACHSURFACE
}
uint32_t s_SetPrivateData(ComObject* self, const uint32_t* tag, const uint8_t* data, uint32_t size, uint32_t) {
    auto& all = surface(self).private_data;
    const std::array key{tag[0], tag[1], tag[2], tag[3]};
    std::erase_if(all, [&](const auto& e) { return e.first == key; });
    all.push_back({key, {data, data + size}});
    return DD_OK;
}
uint32_t s_GetPrivateData(ComObject* self, const uint32_t* tag, uint8_t* out, uint32_t* size) {
    for (const auto& [key, data] : surface(self).private_data) {
        if (!std::equal(key.begin(), key.end(), tag)) continue;
        const uint32_t room = std::exchange(*size, uint32_t(data.size()));
        if (!out || room < data.size()) return 0x887602b2;             // DDERR_MOREDATA
        std::memcpy(out, data.data(), data.size());
        return DD_OK;
    }
    return DDERR_NOTFOUND;
}
uint32_t s_FreePrivateData(ComObject* self, const uint32_t* tag) {
    return std::erase_if(surface(self).private_data, [&](const auto& e) { return std::equal(e.first.begin(), e.first.end(), tag); }) ? DD_OK : DDERR_NOTFOUND;
}
uint32_t s_GetPixelFormat(ComObject* self, PixelFormat* pf) { *pf = surface(self).pf; return DD_OK; }
uint32_t s_GetSurfaceDesc(ComObject* self, Desc* d) { fill_desc(surface(self), d); return DD_OK; }
uint32_t s_GetCaps(ComObject* self, uint32_t* c) { const Surface& s = surface(self); c[0] = s.caps; c[1] = s.caps2; c[2] = c[3] = 0; return DD_OK; }
uint32_t s_Lock(ComObject* self, const WinRect* r, Desc* d, uint32_t, uint32_t) {
    Surface& s = surface(self);
    fill_desc(s, d);
    d->flags |= DDSD_LPSURFACE;
    d->surface = s.pixels + (r ? uint32_t(r->top * s.pitch + r->left * int(s.pf.bits) / 8) : 0);
    ++s.version;
    return DD_OK;
}
uint32_t s_Unlock(ComObject* self, uint32_t) { ++surface(self).version; return DD_OK; }
uint32_t s_Ok1(ComObject*) { return DD_OK; }
uint32_t s_Ok2(ComObject*, uint32_t) { return DD_OK; }
uint32_t s_GetClipper(ComObject*, addr* out) { *out = 0; return 0x887600cd; } // DDERR_NOCLIPPERATTACHED
uint32_t s_GetDDInterface(ComObject*, addr* out) { *out = g_dd; add_ref(ptr<ComObject>(g_dd)); return DD_OK; }
uint32_t s_SetSurfaceDesc(ComObject*, const Desc*, uint32_t) { return DDERR_UNSUPPORTED; }
uint32_t c_SetHWnd(ComObject*, uint32_t, uint32_t) { return DD_OK; }

// ---- Direct3D device ---------------------------------------------------------------------------------
struct VertexBuffer { addr memory = 0; uint32_t fvf = 0, vertices = 0, stride = 0; };
struct Device {
    std::array<uint32_t, 256> rs{};
    std::array<std::array<uint32_t, 32>, 8> tss{};
    addr texture = 0, target = 0;
    std::array<uint32_t, 6> viewport{};
    std::array<std::array<float, 16>, 32> matrices{};
} g_device;

uint8_t texture_slot(gfx::Frame& f) {
    Surface* s = surface_at(g_device.texture);
    if (!s) return gfx::kNoTexture;
    for (size_t i = 0; i < f.textures.size(); ++i) if (f.textures[i].id == s->id) {
        if (f.textures[i].version == s->version + (g_texture_epoch << 32)) return uint8_t(i);
    }
    const auto& pixels = convert(*s);
    f.textures.push_back({s->id, s->version + (g_texture_epoch << 32), s->w, s->h, pixels});
    return uint8_t(f.textures.size() - 1);
}
gfx::State current_state() {
    const auto& rs = g_device.rs;
    gfx::State s;
    s.texture = texture_slot(gfx::recorder().frame());
    s.blend = rs[27]; s.src_blend = uint8_t(rs[19]); s.dst_blend = uint8_t(rs[20]);
    s.z_enable = rs[7]; s.z_write = rs[14]; s.z_func = uint8_t(rs[23]); s.cull = uint8_t(rs[22]);
    s.linear = g_device.tss[0][16] >= 2;
    return s;
}
constexpr uint32_t kTl = 0x1c4; // XYZRHW | DIFFUSE | SPECULAR | TEX1
uint32_t draw_indexed(uint32_t primitive, uint32_t fvf, const void* vertices, uint32_t count, const uint16_t* indices, uint32_t index_count) {
    if (primitive != 4 || fvf != kTl) { log::warn(Cat::Renderer, "unsupported draw: primitive {} fvf {:#x}", primitive, fvf); return DDERR_UNSUPPORTED; }
    gfx::recorder().draw_tl(static_cast<const gfx::TlVertex*>(vertices), count, indices, index_count, current_state());
    return DD_OK;
}
uint32_t d_DrawIndexedPrimitive(ComObject*, uint32_t type, uint32_t fvf, const void* v, uint32_t n, const uint16_t* i, uint32_t ni, uint32_t) { return draw_indexed(type, fvf, v, n, i, ni); }
uint32_t d_DrawPrimitive(ComObject*, uint32_t type, uint32_t fvf, const void* v, uint32_t n, uint32_t) {
    std::vector<uint16_t> idx;
    if (type == 4) for (uint32_t i = 0; i < n; ++i) idx.push_back(uint16_t(i));
    else if (type == 5) for (uint32_t i = 2; i < n; ++i) { idx.push_back(uint16_t(i - 2)); idx.push_back(uint16_t(i & 1 ? i : i - 1)); idx.push_back(uint16_t(i & 1 ? i - 1 : i)); }
    else if (type == 6) for (uint32_t i = 2; i < n; ++i) { idx.push_back(0); idx.push_back(uint16_t(i - 1)); idx.push_back(uint16_t(i)); }
    else return DDERR_UNSUPPORTED;
    return draw_indexed(4, fvf, v, n, idx.data(), uint32_t(idx.size()));
}
uint32_t d_DrawIndexedPrimitiveVB(ComObject*, uint32_t type, ComObject* vb, uint32_t start, uint32_t n, const uint16_t* i, uint32_t ni, uint32_t) {
    const auto& b = *reinterpret_cast<VertexBuffer*>(vb->host);
    if (uint64_t(start) + n > b.vertices) return DDERR_INVALIDPARAMS;
    return draw_indexed(type, b.fvf, ptr<uint8_t>(b.memory) + start * b.stride, n, i, ni);
}
uint32_t d_DrawPrimitiveVB(ComObject* self, uint32_t type, ComObject* vb, uint32_t start, uint32_t n, uint32_t f) {
    const auto& b = *reinterpret_cast<VertexBuffer*>(vb->host);
    if (uint64_t(start) + n > b.vertices) return DDERR_INVALIDPARAMS;
    return d_DrawPrimitive(self, type, b.fvf, ptr<uint8_t>(b.memory) + start * b.stride, n, f);
}
uint32_t d_Clear(ComObject*, uint32_t, const void*, uint32_t flags, uint32_t color, float z, uint32_t) {
    gfx::recorder().clear({color, z, bool(flags & 1), bool(flags & 2)});
    return DD_OK;
}
uint32_t d_SetRenderState(ComObject*, uint32_t i, uint32_t v) { if (i < 256) g_device.rs[i] = v; return DD_OK; }
uint32_t d_GetRenderState(ComObject*, uint32_t i, uint32_t* v) { *v = i < 256 ? g_device.rs[i] : 0; return DD_OK; }
uint32_t d_SetTextureStageState(ComObject*, uint32_t s, uint32_t i, uint32_t v) { if (s < 8 && i < 32) g_device.tss[s][i] = v; return DD_OK; }
uint32_t d_GetTextureStageState(ComObject*, uint32_t s, uint32_t i, uint32_t* v) { *v = s < 8 && i < 32 ? g_device.tss[s][i] : 0; return DD_OK; }
uint32_t d_SetTexture(ComObject*, uint32_t stage, addr t) { if (!stage) g_device.texture = t; return DD_OK; }
uint32_t d_GetTexture(ComObject*, uint32_t stage, addr* t) { *t = stage ? 0 : g_device.texture; if (*t) add_ref(ptr<ComObject>(*t)); return DD_OK; }
uint32_t d_SetTransform(ComObject*, uint32_t i, const float* m) { if (i < 32) std::memcpy(g_device.matrices[i].data(), m, 64); return DD_OK; }
uint32_t d_GetTransform(ComObject*, uint32_t i, float* m) { if (i < 32) std::memcpy(m, g_device.matrices[i].data(), 64); return DD_OK; }
uint32_t d_SetViewport(ComObject*, const uint32_t* v) { std::memcpy(g_device.viewport.data(), v, 24); return DD_OK; }
uint32_t d_GetViewport(ComObject*, uint32_t* v) { std::memcpy(v, g_device.viewport.data(), 24); return DD_OK; }
uint32_t d_SetRenderTarget(ComObject*, ComObject* t, uint32_t) { g_device.target = to_guest(t); return DD_OK; }
uint32_t d_GetRenderTarget(ComObject*, addr* t) { *t = g_device.target; if (*t) add_ref(ptr<ComObject>(*t)); return DD_OK; }
uint32_t d_GetDirect3D(ComObject*, addr* out) { *out = g_d3d; add_ref(ptr<ComObject>(g_d3d)); return DD_OK; }
uint32_t d_ValidateDevice(ComObject*, uint32_t* passes) { *passes = 1; return DD_OK; }
uint32_t d_Load(ComObject*, ComObject* dst, const int32_t* at, ComObject* src, const WinRect* from, uint32_t) {
    const WinRect r = from ? *from : whole(surface(src));
    const WinRect to{at ? at[0] : 0, at ? at[1] : 0, (at ? at[0] : 0) + r.right - r.left, (at ? at[1] : 0) + r.bottom - r.top};
    return s_Blt(dst, &to, src, &r, 0, nullptr);
}

struct Caps { uint32_t dev_caps, line[14], tri[14], render_depth, z_depth, min_w, min_h, max_w, max_h, repeat, aspect, anisotropy; float guard[5]; uint32_t stencil, fvf, tex_ops; uint16_t stages, textures; uint32_t max_lights; float max_w_value; uint32_t guid[4]; uint16_t clip_planes, blend_matrices; uint32_t vp_caps, reserved[4]; };
static_assert(sizeof(Caps) == 236);
constexpr uint32_t kHal[4] = {0x84e63de0, 0x11cf46aa, 0x00006f81, 0x6e1520c0};
void device_caps(Caps* c) {
    *c = {};
    constexpr uint32_t dev = 0x10 | 0x40 | 0x80 | 0x100 | 0x200 | 0x400 | 0x1000 | 0x2000 | 0x4000 | 0x8000 | 0x80000; // no T&L device: like a TNT-class accelerator
    c->dev_caps = dev | 1;
    // size, misc, raster, zcmp, srcblend, destblend, alphacmp, shade, texture, filter, blend, address, stipple w/h
    const uint32_t prim[14] = {56, 0x72, 0x7fff91, 0xff, 0x1fff, 0x1fff, 0xff, 0x3fffff, 0x7ff & ~0x20u, 0x0703073f, 0xff, 0x1f, 0, 0};
    std::memcpy(c->line, prim, sizeof prim); std::memcpy(c->tri, prim, sizeof prim);
    c->render_depth = 0x400 | 0x100; c->z_depth = 0x400 | 0x100;   // 16 and 32 bit
    c->min_w = c->min_h = 1; c->max_w = c->max_h = 2048; c->repeat = 8192; c->aspect = 2048; c->anisotropy = 16;
    c->guard[0] = c->guard[1] = -32768; c->guard[2] = c->guard[3] = 32768;
    c->stencil = 0xff; c->fvf = 8 | 0x80000; c->tex_ops = 0x03ffffff; c->stages = 8; c->textures = 2; c->max_lights = 0; c->max_w_value = 1e10f;
    std::memcpy(c->guid, kHal, 16);
}
uint32_t d_GetCaps(ComObject*, Caps* c) { device_caps(c); return DD_OK; }
uint32_t enum_formats(addr callback, uint32_t context, std::initializer_list<PixelFormat> formats) {
    const addr p = alloc(sizeof(PixelFormat));
    for (const auto& f : formats) { ref<PixelFormat>(p) = f; if (!call(callback, {p, context})) break; }
    guest::free(p);
    return DD_OK;
}
uint32_t d_EnumTextureFormats(ComObject*, addr callback, uint32_t context) { return enum_formats(callback, context, {k565, k1555, k4444, k555, k8888}); }

// ---- vertex buffers ----------------------------------------------------------------------------------
uint32_t stride_of(uint32_t fvf) {
    constexpr uint32_t position[8] = {0, 12, 16, 16, 20, 24, 28, 32};
    return position[(fvf >> 1) & 7] + (fvf & 0x10 ? 12 : 0) + (fvf & 0x40 ? 4 : 0) + (fvf & 0x80 ? 4 : 0) + ((fvf >> 8) & 15) * 8;
}
uint32_t v_Release(ComObject* o) {
    if (--o->refs) return o->refs;
    auto* b = reinterpret_cast<VertexBuffer*>(o->host);
    guest::free(b->memory); delete b; guest::free(to_guest(o));
    return 0;
}
uint32_t v_Lock(ComObject* o, uint32_t, addr* out, uint32_t* size) { auto& b = *reinterpret_cast<VertexBuffer*>(o->host); *out = b.memory; if (size) *size = b.vertices * b.stride; return DD_OK; }
uint32_t v_GetDesc(ComObject* o, uint32_t* d) { auto& b = *reinterpret_cast<VertexBuffer*>(o->host); d[1] = 0; d[2] = b.fvf; d[3] = b.vertices; return DD_OK; }

// ---- IDirect3D7 ----------------------------------------------------------------------------------------
uint32_t i_CreateVertexBuffer(ComObject*, const uint32_t* d, addr* out, uint32_t) {
    auto* b = new VertexBuffer{0, d[2], d[3], stride_of(d[2])};
    b->memory = alloc(size_t(b->vertices) * b->stride + 64);
    *out = make_com_object(g_vb_vt, b);
    log::debug(Cat::Renderer, "vertex buffer: {} vertices, fvf {:#x}", b->vertices, b->fvf);
    return DD_OK;
}
uint32_t i_CreateDevice(ComObject*, const uint32_t*, ComObject* target, addr* out) {
    g_device = {};
    auto& rs = g_device.rs; // Direct3D 7 defaults that matter here
    rs[7] = 1; rs[8] = 3; rs[9] = 2; rs[14] = 1; rs[19] = 2; rs[20] = 1; rs[22] = 3; rs[23] = 4; rs[25] = 8; rs[136] = 1; rs[137] = 1;
    g_device.tss[0][16] = 1; g_device.tss[0][17] = 1; g_device.tss[0][18] = 1;
    g_device.target = to_guest(target);
    *out = make_com_object(g_dev_vt, &g_device);
    return DD_OK;
}
uint32_t i_EnumDevices(ComObject*, addr callback, uint32_t context) {
    const addr block = alloc(sizeof(Caps) + 128);
    device_caps(ptr<Caps>(block));
    const addr description = block + sizeof(Caps), name = description + 64;
    std::strcpy(ptr<char>(description), "axy-runtime native renderer"); std::strcpy(ptr<char>(name), "Direct3D HAL");
    call(callback, {description, name, block, context});
    guest::free(block);
    return DD_OK;
}
uint32_t i_EnumZBufferFormats(ComObject*, const uint32_t*, addr callback, uint32_t context) { return enum_formats(callback, context, {kZ16}); }

// ---- IDirectDraw7 ----------------------------------------------------------------------------------------
uint32_t query(ComObject*, const uint32_t* iid, addr* out) {
    const addr self = iid[0] == 0xf5049e77 ? g_d3d : iid[0] == 0x15e65ec0 ? g_dd : 0; // IID_IDirect3D7, IID_IDirectDraw7
    *out = self;
    if (!self) { log::warn(Cat::Compat, "QueryInterface for unknown {:08x}", iid[0]); return E_NOINTERFACE; }
    add_ref(ptr<ComObject>(self));
    return DD_OK;
}
uint32_t no_query(ComObject*, const uint32_t*, addr* out) { *out = 0; return E_NOINTERFACE; }
uint32_t w_CreateClipper(ComObject*, uint32_t, addr* out, uint32_t) { *out = make_com_object(g_clipper_vt, nullptr); return DD_OK; }
uint32_t w_CreateSurface(ComObject*, const Desc* d, addr* out, uint32_t) {
    const bool primary = d->caps & DDSCAPS_PRIMARY;
    const int w = !primary && d->flags & DDSD_WIDTH ? int(d->width) : g_options.screen_width;
    const int h = !primary && d->flags & DDSD_HEIGHT ? int(d->height) : g_options.screen_height;
    if (w <= 0 || h <= 0 || w > 8192 || h > 8192) return DDERR_INVALIDPARAMS;
    const PixelFormat pf = d->caps & DDSCAPS_ZBUFFER ? kZ16 : !primary && d->flags & DDSD_PIXELFORMAT && d->pf.bits ? d->pf : k565;
    if (pf.bits != 16 && pf.bits != 32) return DDERR_UNSUPPORTED;
    const addr first = new_surface(w, h, pf, d->caps | DDSCAPS_VIDEO | (primary ? uint32_t(DDSCAPS_FRONTBUFFER) : 0u), d->caps2);
    Surface* s = surface_at(first);
    if (primary) gfx::recorder().set_size(w, h);
    if (d->flags & DDSD_TEXTURESTAGE) s->stage = d->stage;
    if (primary && d->flags & DDSD_BACKBUFFERCOUNT && d->back_buffers)
        s->next = new_surface(w, h, pf, DDSCAPS_BACKBUFFER | DDSCAPS_FLIP | DDSCAPS_COMPLEX | DDSCAPS_VIDEO | (d->caps & DDSCAPS_3DDEVICE), 0);
    if (d->caps & DDSCAPS_MIPMAP) {
        uint32_t levels = d->flags & DDSD_MIPMAPCOUNT && d->mips ? d->mips : uint32_t(std::bit_width(unsigned(std::max(w, h))));
        s->mips = levels;
        Surface* last = s;
        for (int mw = w, mh = h; --levels && (mw > 1 || mh > 1);) {
            mw = std::max(mw / 2, 1); mh = std::max(mh / 2, 1);
            last->next = new_surface(mw, mh, pf, s->caps, s->caps2 | 0x10 /* mip sublevel */);
            last = surface_at(last->next);
            last->mips = levels;
        }
    }
    log::debug(Cat::Renderer, "surface {}x{} {} bit caps {:#x} mips {}", w, h, pf.bits, d->caps, s->mips);
    *out = first;
    return DD_OK;
}
constexpr std::array<std::pair<int, int>, 8> kModes{{{640, 480}, {800, 600}, {1024, 768}, {1152, 864}, {1280, 960}, {1600, 1200}, {512, 384}, {320, 240}}};
uint32_t w_EnumDisplayModes(ComObject*, uint32_t, const Desc*, uint32_t context, addr callback) {
    const addr block = alloc(sizeof(Desc));
    for (const auto& pf : {k565, k8888}) for (const auto& [w, h] : kModes) {
        Desc& d = ref<Desc>(block);
        d = {};
        d.size = sizeof d; d.flags = DDSD_HEIGHT | DDSD_WIDTH | DDSD_PITCH | DDSD_PIXELFORMAT | 0x40000;
        d.width = uint32_t(w); d.height = uint32_t(h); d.pitch = uint32_t(w) * pf.bits / 8; d.mips = 60; d.pf = pf; // mips: refresh rate
        if (!call(callback, {block, context})) { guest::free(block); return DD_OK; }
    }
    guest::free(block);
    return DD_OK;
}
uint32_t w_GetDisplayMode(ComObject*, Desc* d) {
    const uint32_t size = d->size;
    std::memset(d, 0, sizeof *d);
    d->size = size; d->flags = DDSD_HEIGHT | DDSD_WIDTH | DDSD_PITCH | DDSD_PIXELFORMAT | 0x40000;
    d->width = uint32_t(g_options.screen_width); d->height = uint32_t(g_options.screen_height); d->pitch = d->width * 2; d->mips = 60; d->pf = k565;
    return DD_OK;
}
uint32_t w_GetCaps(ComObject*, uint32_t* driver, uint32_t* hel) {
    for (uint32_t* c : {driver, hel}) if (c) {
        const uint32_t size = std::min(c[0], 380u);
        std::memset(c + 1, 0, size - 4);
        c[1] = 0x1 | 0x40 | 0x400 | 0x4000000 | 0x80;                  // 3D, blit, stretch, colour fill, clip
        c[2] = 0x80000 | 0x400000 | 0x20000000;                        // windowed 3D, wide surfaces, managed textures
        c[15] = c[16] = 64u << 20;                                    // video memory
        c[46] = DDSCAPS_TEXTURE | DDSCAPS_MIPMAP | DDSCAPS_ZBUFFER | DDSCAPS_3DDEVICE | DDSCAPS_FLIP | DDSCAPS_COMPLEX | DDSCAPS_VIDEO | DDSCAPS_PRIMARY | DDSCAPS_BACKBUFFER;
        if (size >= 380) c[91] = c[46];
    }
    return DD_OK;
}
uint32_t w_SetDisplayMode(ComObject*, uint32_t w, uint32_t h, uint32_t bpp, uint32_t, uint32_t) {
    log::info(Cat::Renderer, "display mode {}x{}x{}", w, h, bpp);
    set_screen_size(int(w), int(h));
    return DD_OK;
}
uint32_t w_SetCooperativeLevel(ComObject*, uint32_t, uint32_t) { return DD_OK; }
uint32_t w_GetVerticalBlankStatus(ComObject*, uint32_t* v) { *v = 1; return DD_OK; }
uint32_t w_GetAvailableVidMem(ComObject*, const uint32_t*, uint32_t* total, uint32_t* available) { if (total) *total = 64u << 20; if (available) *available = 60u << 20; return DD_OK; }
uint32_t w_GetDeviceIdentifier(ComObject*, uint8_t* id, uint32_t) {
    std::memset(id, 0, 0x430);
    std::strcpy(reinterpret_cast<char*>(id), "axy-runtime"); std::strcpy(reinterpret_cast<char*>(id) + 512, "axy-runtime native renderer");
    return DD_OK;
}
uint32_t w_WaitForVerticalBlank(ComObject*, uint32_t, uint32_t) { return DD_OK; }
uint32_t w_GetMonitorFrequency(ComObject*, uint32_t* hz) { *hz = 60; return DD_OK; }

void unsupported(Call& c) { log::warn(Cat::Compat, "unsupported DirectX method {} (from {})", c.name, describe(c.r.eip)); c.r.eax = DDERR_UNSUPPORTED; }
// Every slot has its argument count (including `this`), so an unexpected call still pops correctly.
template <size_t N> addr table(const char* what, const std::array<uint8_t, N>& arg_counts, std::initializer_list<std::pair<uint32_t, addr>> known) {
    std::array<addr, N> v{};
    for (auto [slot, thunk] : known) v[slot] = thunk;
    static std::vector<std::unique_ptr<std::string>> names; // thunks keep the pointer
    for (size_t i = 0; i < N; ++i) if (!v[i]) v[i] = make_thunk(names.emplace_back(std::make_unique<std::string>(std::format("{} slot {}", what, i)))->c_str(), &unsupported, arg_counts[i] * 4u);
    return make_vtable(v);
}
uint32_t DirectDrawCreateEx(uint32_t, addr* out, const uint32_t*, uint32_t) { *out = g_dd; add_ref(ptr<ComObject>(g_dd)); return DD_OK; }
uint32_t DirectDrawCreate(uint32_t, addr* out, uint32_t) { *out = g_dd; add_ref(ptr<ComObject>(g_dd)); return DD_OK; }
uint32_t DirectDrawEnumerateExA(addr callback, uint32_t context, uint32_t) {
    const addr s = guest::strdup("Primary Display Driver"), n = guest::strdup("display");
    call(callback, {0, s, n, context, 0});
    guest::free(s); guest::free(n);
    return DD_OK;
}
} // namespace

void register_ddraw7() {
    // Texture contents are guest memory; the new epoch makes the renderers fetch them again.
    add_snapshot_state([] { return std::any(g_device); }, [](const std::any& v) { g_device = std::any_cast<Device>(v); ++g_texture_epoch; });
#define M(fn) stdcall_thunk<fn>(#fn)
    g_dd_vt = table<30>("IDirectDraw7", {3, 1, 1, 1, 4, 5, 4, 3, 5, 5, 1, 3, 2, 3, 2, 2, 2, 2, 2, 1, 3, 6, 3, 4, 3, 1, 1, 3, 4, 3},
        {{0, M(query)}, {1, M(add_ref)}, {2, M(plain_release)}, {3, M(s_Ok1)}, {4, M(w_CreateClipper)}, {6, M(w_CreateSurface)}, {8, M(w_EnumDisplayModes)}, {10, M(s_Ok1)}, {11, M(w_GetCaps)}, {12, M(w_GetDisplayMode)},
         {15, M(w_GetMonitorFrequency)}, {17, M(w_GetVerticalBlankStatus)}, {19, M(s_Ok1)}, {20, M(w_SetCooperativeLevel)}, {21, M(w_SetDisplayMode)}, {22, M(w_WaitForVerticalBlank)}, {23, M(w_GetAvailableVidMem)},
         {25, M(s_Ok1)}, {26, M(s_Ok1)}, {27, M(w_GetDeviceIdentifier)}});
    g_surface_vt = table<49>("IDirectDrawSurface7", {3, 1, 1, 2, 2, 6, 4, 6, 3, 3, 4, 3, 3, 2, 2, 2, 3, 2, 2, 3, 2, 2, 2, 3, 1, 5, 2, 1, 2, 3, 3, 2, 2, 6, 2, 3, 2, 2, 2, 3, 5, 4, 2, 2, 1, 2, 2, 2, 2},
        {{0, M(no_query)}, {1, M(add_ref)}, {2, M(s_Release)}, {3, M(s_AddAttachedSurface)}, {5, M(s_Blt)}, {7, M(s_BltFast)}, {8, M(s_DeleteAttachedSurface)}, {9, M(s_EnumAttachedSurfaces)}, {11, M(s_Flip)}, {12, M(s_GetAttachedSurface)}, {13, M(s_Ok2)}, {14, M(s_GetCaps)},
         {15, M(s_GetClipper)}, {18, M(s_Ok2)}, {21, M(s_GetPixelFormat)}, {22, M(s_GetSurfaceDesc)}, {24, M(s_Ok1)}, {25, M(s_Lock)}, {27, M(s_Ok1)}, {28, M(s_Ok2)}, {32, M(s_Unlock)}, {36, M(s_GetDDInterface)}, {39, M(s_SetSurfaceDesc)}, {40, M(s_SetPrivateData)}, {41, M(s_GetPrivateData)}, {42, M(s_FreePrivateData)}});
    g_clipper_vt = table<9>("IDirectDrawClipper", {3, 1, 1, 4, 2, 3, 2, 3, 3}, {{0, M(no_query)}, {1, M(add_ref)}, {2, M(plain_release)}, {8, M(c_SetHWnd)}});
    g_d3d_vt = table<8>("IDirect3D7", {3, 1, 1, 3, 4, 4, 4, 1},
        {{0, M(query)}, {1, M(add_ref)}, {2, M(plain_release)}, {3, M(i_EnumDevices)}, {4, M(i_CreateDevice)}, {5, M(i_CreateVertexBuffer)}, {6, M(i_EnumZBufferFormats)}, {7, M(s_Ok1)}});
    g_vb_vt = table<9>("IDirect3DVertexBuffer7", {3, 1, 1, 4, 1, 8, 2, 3, 8}, {{0, M(no_query)}, {1, M(add_ref)}, {2, M(v_Release)}, {3, M(v_Lock)}, {4, M(s_Ok1)}, {6, M(v_GetDesc)}});
    g_dev_vt = table<49>("IDirect3DDevice7", {3, 1, 1, 2, 3, 1, 1, 2, 3, 2, 7, 3, 3, 2, 3, 2, 2, 2, 3, 3, 3, 3, 1, 2, 2, 6, 8, 2, 2, 6, 8, 6, 8, 6, 3, 3, 4, 4, 2, 2, 2, 2, 3, 6, 3, 3, 3, 3, 4},
        {{0, M(no_query)}, {1, M(add_ref)}, {2, M(plain_release)}, {3, M(d_GetCaps)}, {4, M(d_EnumTextureFormats)}, {5, M(s_Ok1)}, {6, M(s_Ok1)}, {7, M(d_GetDirect3D)}, {8, M(d_SetRenderTarget)}, {9, M(d_GetRenderTarget)}, {10, M(d_Clear)},
         {11, M(d_SetTransform)}, {12, M(d_GetTransform)}, {13, M(d_SetViewport)}, {15, M(d_GetViewport)}, {20, M(d_SetRenderState)}, {21, M(d_GetRenderState)}, {25, M(d_DrawPrimitive)}, {26, M(d_DrawIndexedPrimitive)}, {31, M(d_DrawPrimitiveVB)}, {32, M(d_DrawIndexedPrimitiveVB)},
         {34, M(d_GetTexture)}, {35, M(d_SetTexture)}, {36, M(d_GetTextureStageState)}, {37, M(d_SetTextureStageState)}, {38, M(d_ValidateDevice)}, {42, M(d_Load)}});
    g_dd = make_com_object(g_dd_vt, nullptr);
    g_d3d = make_com_object(g_d3d_vt, nullptr);
    ref<ComObject>(g_dd).refs = ref<ComObject>(g_d3d).refs = 1u << 20; // singletons, never freed
    AXY_EXPORT("ddraw", DirectDrawCreateEx); AXY_EXPORT("ddraw", DirectDrawCreate); AXY_EXPORT("ddraw", DirectDrawEnumerateExA);
#undef M
}

gfx::State render_state() { return current_state(); }
void set_screen_size(int w, int h) { g_options.screen_width = w; g_options.screen_height = h; gfx::recorder().set_size(w, h); centre_pointer(); }
} // namespace axy::win32
