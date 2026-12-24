// The device interface on OpenGL 4.5 with direct state access. Rows of a picture run from the top here as well: clip space
// uses OpenGL's lower left origin, so y = -1 is the first row in memory. Only the window itself is turned over.
#include <SDL3/SDL.h>
#include <algorithm>
#include <bit>
#include <cstring>
#include "common/device.h"
#include "core/log.h"
#include "opengl/shaders.h"
#include "renderer/backend.h"

namespace axy::render::opengl {
namespace {
using log::Cat;
constexpr size_t kChunk = 8u << 20;
constexpr uint32_t kQueries = 128;
constexpr GLuint kPlainUnit = 10, kLightUnit = 11, kShadowUnit = 12; // as in shaders/api.glsl
enum Filter { kLinearWrap, kNearestWrap, kAnisotropicWrap, kLinearClamp, kCompare, kFilters }; // the first three as the shaders number them

struct Texture {
    GLuint id = 0, plain = 0;                   // plain: stored values of an sRGB picture
    std::array<GLuint, 12> level{};
    GLenum format = 0;
    uint64_t bytes = 0;
};
Texture* native(const Image* i) { return i ? static_cast<Texture*>(i->impl) : nullptr; }

struct FormatInfo { GLenum internal, layout, type; uint32_t bytes; };
FormatInfo info_of(Format f) {
    switch (f) {
    case Format::Rgba8: return {GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 4};
    case Format::Rgb10A2: return {GL_RGB10_A2, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, 4};
    case Format::Rgba16f: return {GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, 8};
    case Format::R11G11B10f: return {GL_R11F_G11F_B10F, GL_RGB, GL_UNSIGNED_INT_10F_11F_11F_REV, 4};
    case Format::Rg16f: return {GL_RG16F, GL_RG, GL_HALF_FLOAT, 4};
    case Format::Rg32f: return {GL_RG32F, GL_RG, GL_FLOAT, 8};
    case Format::R32f: return {GL_R32F, GL_RED, GL_FLOAT, 4};
    case Format::R16f: return {GL_R16F, GL_RED, GL_HALF_FLOAT, 2};
    case Format::Rg8: return {GL_RG8, GL_RG, GL_UNSIGNED_BYTE, 2};
    case Format::R8: return {GL_R8, GL_RED, GL_UNSIGNED_BYTE, 1};
    case Format::Depth32f: return {GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT, 4};
    case Format::None: case Format::Window: break;
    }
    return {};
}
GLenum blend_factor(uint8_t d3d) {
    switch (d3d) {
    case 1: return GL_ZERO;
    case 3: return GL_SRC_COLOR;
    case 4: return GL_ONE_MINUS_SRC_COLOR;
    case 5: return GL_SRC_ALPHA;
    case 6: return GL_ONE_MINUS_SRC_ALPHA;
    case 9: return GL_DST_COLOR;
    case 10: return GL_ONE_MINUS_DST_COLOR;
    default: return GL_ONE;
    }
}
GLenum compare(uint8_t d3d, bool reversed) {
    switch (d3d) {
    case 1: return GL_NEVER;
    case 2: return reversed ? GL_GREATER : GL_LESS;
    case 3: return GL_EQUAL;
    case 4: return reversed ? GL_GEQUAL : GL_LEQUAL;
    case 5: return reversed ? GL_LESS : GL_GREATER;
    case 6: return GL_NOTEQUAL;
    case 7: return reversed ? GL_LEQUAL : GL_GEQUAL;
    default: return GL_ALWAYS;
    }
}
void enable(GLenum what, bool on) { on ? glEnable(what) : glDisable(what); }

uint32_t g_messages = 0;
void APIENTRY on_message(GLenum, GLenum type, GLuint, GLenum severity, GLsizei, const GLchar* text, const void*) {
    if (severity == GL_DEBUG_SEVERITY_NOTIFICATION || severity == GL_DEBUG_SEVERITY_LOW || type == GL_DEBUG_TYPE_PERFORMANCE) return;
    ++g_messages;
    log::write(severity == GL_DEBUG_SEVERITY_HIGH ? log::Level::Error : log::Level::Warn, Cat::Renderer, text);
}

struct Buffer { GLuint id = 0; std::byte* data = nullptr; size_t size = 0; };
struct Slice { GLuint buffer = 0; size_t offset = 0, size = 0; std::byte* data = nullptr; };

class OpenGLDevice final : public Device {
public:
    bool init(const BackendRequest&, std::string& error);
    ~OpenGLDevice() override;

    bool begin() override;
    bool submit() override {
        now().done = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        glFlush();
        return true;
    }
    bool finish() override { context_->activate(); glFinish(); collect_times(now()); return !lost_; }
    bool lost() const override { return lost_; }
    void lose() override { lost_ = true; }
    void wait_idle() override { context_->activate(); glFinish(); }
    uint32_t messages() const override { return g_messages; }

    void set_vsync(bool on) override { context_->activate(); if (window_) SDL_GL_SetSwapInterval(on ? 1 : 0); }
    void set_low_latency(bool on) override { low_latency_ = on; }
    void set_hdr(bool on, float) override {
        if (on && !told_hdr_) log::info(Cat::Renderer, "the OpenGL renderer has no HDR output; using SDR");
        told_hdr_ |= on;
    }
    bool hdr() const override { return false; }
    Image* acquire() override {
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(window_, &w, &h);
        if (w <= 0 || h <= 0) return nullptr;
        target_ = {this, uint32_t(w), uint32_t(h), 1, 1, Format::Window};
        return &target_;
    }
    bool present() override {
        submit();
        if (!SDL_GL_SwapWindow(window_)) log::debug(Cat::Renderer, "the window was not updated: {}", SDL_GetError());
        if (low_latency_) glFinish();           // no picture waits in the driver's queue
        return true;
    }

    bool ensure(Image&, const ImageInfo&) override;
    void release(Image&) override;
    bool upload_picture(Image&, const uint32_t* rgba, uint32_t width, uint32_t height, bool mips) override;
    bool upload(Image& i, uint32_t level, const void* data, size_t) override {
        const FormatInfo f = info_of(i.format);
        glTextureSubImage2D(native(&i)->id, GLint(level), 0, 0, GLsizei(std::max(i.width >> level, 1u)), GLsizei(std::max(i.height >> level, 1u)), f.layout, f.type, data);
        return true;
    }
    void copy_back(Image& i) override { copied_ = i; }
    bool take_copy(uint32_t* rgba) override {
        if (!copied_) return false;
        context_->activate();
        settle(GL_TEXTURE_UPDATE_BARRIER_BIT);
        glGetTextureImage(native(&copied_)->id, 0, GL_RGBA, GL_UNSIGNED_BYTE, GLsizei(copied_.width * copied_.height * 4), rgba);
        copied_ = {};
        return true;
    }

    bool make_geometry(size_t vertex_bytes, size_t index_bytes) override {
        context_->activate();
        return make_buffer(vertices_, vertex_bytes, false) && make_buffer(indices_, index_bytes, false);
    }
    void write_geometry(bool vertices, size_t offset, const void* data, size_t bytes) override {
        const Slice s = stream(std::as_bytes(std::span(static_cast<const std::byte*>(data), bytes)));
        if (s.data) glCopyNamedBufferSubData(s.buffer, vertices ? vertices_.id : indices_.id, GLintptr(s.offset), GLintptr(offset), GLsizeiptr(bytes));
    }
    void geometry_written() override {}         // commands run in order
    void set_pictures(std::span<Image* const> slots, uint64_t) override { std::ranges::copy(slots, pictures_.begin()); }
    bool set_frame_data(const FrameData&) override;

    void compute(const char* name, Shader, std::initializer_list<Source> sampled, std::initializer_list<Source> storage, uint32_t width, uint32_t height, std::span<const std::byte> push) override;
    void begin_rendering(std::initializer_list<ColorTarget>, const DepthTarget&, uint32_t width, uint32_t height) override;
    void end_rendering() override {
        if (resolve_to_) glBlitNamedFramebuffer(drawing_, resolve_to_, 0, 0, GLint(width_), GLint(height_), 0, 0, GLint(width_), GLint(height_), GL_COLOR_BUFFER_BIT, GL_NEAREST);
        resolve_to_ = 0;
    }
    void prepare(std::initializer_list<Source>) override {}
    void bind_images(std::initializer_list<Source>) override;
    bool bind(const PipelineKey&) override;
    void warm_up(std::span<const PipelineKey> keys, std::span<const Shader> compute) override {
        for (const PipelineKey& k : keys) program(k.vertex, k.fragment);
        for (const Shader s : compute) program(s, Shader::Count);
    }
    uint32_t pipelines_made() const override { return uint32_t(programs_.size()); }
    void push(std::span<const std::byte>) override;
    void picture(uint32_t slot, int sampler) override {
        slot = std::min(slot, kPictures - 1);   // the last slot is always the white picture
        if (slot == picture_ && sampler == picture_filter_) return;
        picture_ = slot;
        picture_filter_ = sampler;
        const Texture* t = native(pictures_[slot]);
        if (!t) return;
        glBindTextureUnit(kPlainUnit, t->plain); glBindSampler(kPlainUnit, samplers_[size_t(sampler)]);
        glBindTextureUnit(kLightUnit, t->id); glBindSampler(kLightUnit, samplers_[size_t(sampler)]);
    }
    void viewport(float x, float y, float w, float h) override {
        const GLint left = GLint(x), low = drawing_ ? GLint(y) : GLint(float(height_) - y - h); // the window counts from below
        glViewport(left, low, GLsizei(w), GLsizei(h));
        glScissor(left, low, GLsizei(w), GLsizei(h));
    }
    void cull(bool back_faces) override { enable(GL_CULL_FACE, back_faces); }
    void depth_state(bool test, bool write, uint8_t function, bool reversed) override {
        enable(GL_DEPTH_TEST, test);
        glDepthMask(write);
        glDepthFunc(compare(function, reversed));
    }
    void depth_bias(float slope) override { glPolygonOffset(slope, 0); }
    void clear(const float* color, const float* depth, uint32_t width, uint32_t height) override {
        glScissor(0, 0, GLsizei(width), GLsizei(height));
        if (color) glClearNamedFramebufferfv(drawing_, GL_COLOR, 0, color);
        if (depth) { glDepthMask(GL_TRUE); glClearNamedFramebufferfv(drawing_, GL_DEPTH, 0, depth); }
    }
    void draw_indexed(Indices from, uint32_t count, uint32_t first, uint32_t base_vertex, uint32_t instance) override {
        start_at(instance);
        const bool meshes = from == Indices::Meshes;
        const GLuint wanted = meshes ? indices_.id : tl_indices_.buffer;
        if (elements_ != wanted) { glVertexArrayElementBuffer(vertex_array_, wanted); elements_ = wanted; }
        const size_t offset = meshes ? size_t(first) * 4 : tl_indices_.offset + size_t(first) * 2;
        glDrawElementsInstancedBaseVertex(GL_TRIANGLES, GLsizei(count), meshes ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT, reinterpret_cast<const void*>(offset), 1, GLint(base_vertex));
    }
    void draw(uint32_t vertices, uint32_t instances, uint32_t first_vertex, uint32_t first_instance) override {
        start_at(first_instance);
        glDrawArraysInstanced(GL_TRIANGLES, GLint(first_vertex), GLsizei(vertices), GLsizei(instances));
    }
    void timestamp(const char* name) override {
        Slot& s = now();
        if (s.names.size() == kQueries) return;
        glQueryCounter(s.queries[s.names.size()], GL_TIMESTAMP);
        s.names.push_back(name);
    }

    const std::vector<PassTime>& passes() const override { return times_.passes(); }
    float gpu_ms() const override { return times_.total(); }
    uint64_t memory_in_use() const override { return memory_; }

private:
    struct Slot {
        std::vector<Buffer> chunks;
        size_t chunk = 0, used = 0;
        std::array<GLuint, kQueries> queries{};
        std::vector<const char*> names;
        GLsync done = nullptr;
    };
    struct Program { Shader first, second; GLuint id; GLint instance; uint32_t started; };
    struct Framebuffer { std::array<GLuint, 3> images; GLuint id; };

    Slot& now() { return slots_[slot_]; }
    void collect_times(Slot&);
    // Shader writes to images become visible to what follows; needed once after any number of them.
    void settle(GLbitfield what = GL_TEXTURE_FETCH_BARRIER_BIT | GL_SHADER_IMAGE_ACCESS_BARRIER_BIT | GL_FRAMEBUFFER_BARRIER_BIT) { if (written_) glMemoryBarrier(what); }
    bool make_buffer(Buffer&, size_t bytes, bool mapped);
    Slice reserve(size_t bytes);
    Slice stream(std::span<const std::byte> a, std::span<const std::byte> b = {}) {
        const Slice s = reserve(a.size() + b.size());
        if (s.data && !a.empty()) std::memcpy(s.data, a.data(), a.size());
        if (s.data && !b.empty()) std::memcpy(s.data + a.size(), b.data(), b.size());
        return s;
    }
    Program* program(Shader first, Shader second);
    GLuint framebuffer(GLuint color0, GLuint color1, GLuint depth);
    void start_at(uint32_t instance) {
        if (!program_ || program_->instance < 0 || program_->started == instance) return;
        glProgramUniform1i(program_->id, program_->instance, GLint(instance));
        program_->started = instance;
    }
    void sample(GLuint unit, const Source&);

    std::unique_ptr<Context> context_;
    SDL_Window* window_ = nullptr;
    std::array<Slot, kFramesInFlight> slots_;
    uint32_t slot_ = 0;
    std::array<GLuint, kFilters> samplers_{};
    std::vector<std::unique_ptr<Program>> programs_;
    std::vector<Framebuffer> framebuffers_;
    Buffer vertices_, indices_;
    Slice tl_indices_;
    std::array<Image*, kPictures> pictures_{};
    Image target_, copied_, no_shadows_;
    PassTimes times_;
    uint64_t memory_ = 0;
    size_t alignment_ = 256;
    GLuint vertex_array_ = 0, elements_ = 0, drawing_ = 0, resolve_to_ = 0;
    uint32_t width_ = 0, height_ = 0, picture_ = ~0u;
    int picture_filter_ = -1;
    Program* program_ = nullptr;
    bool written_ = false, lost_ = false, told_hdr_ = false, low_latency_ = false;
};

// ------------------------------------------------------------------------------------------------ life

bool OpenGLDevice::init(const BackendRequest& r, std::string& error) {
    window_ = r.window;
    context_ = Context::create(r.window, error);
    if (!context_) return false;
    if (debug_wanted()) {
        glEnable(GL_DEBUG_OUTPUT);
        glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
        glDebugMessageCallback(on_message, nullptr);
    }
    const auto number = [](GLenum what) { GLint v = 0; glGetIntegerv(what, &v); return v; };
    const auto text = [](GLenum what) { const auto* s = reinterpret_cast<const char*>(glGetString(what)); return std::string(s ? s : ""); };
    if (number(GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS) < 6 || number(GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS) < 12) { error = "the driver allows too few storage buffers in vertex shaders"; return false; }
    alignment_ = size_t(std::max({number(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT), number(GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT), 16}));

    info_.backend = "opengl";
    info_.name = text(GL_RENDERER);
    info_.driver = text(GL_VERSION);
    info_.discrete = text(GL_VENDOR).starts_with("NVIDIA"); // OpenGL does not tell; the others make both kinds
    info_.max_size = uint32_t(number(GL_MAX_TEXTURE_SIZE));
    info_.sample_counts = 1 | 2 | 4 | 8;
    for (const GLenum format : {GL_RGBA8, GL_RGBA16F, GL_DEPTH_COMPONENT32F}) {
        GLint list[16]{}, count = 0;
        glGetInternalformativ(GL_TEXTURE_2D_MULTISAMPLE, format, GL_NUM_SAMPLE_COUNTS, 1, &count);
        glGetInternalformativ(GL_TEXTURE_2D_MULTISAMPLE, format, GL_SAMPLES, 16, list);
        uint32_t mask = 1;
        for (GLint i = 0; i < std::min(count, 16); ++i) mask |= uint32_t(list[i]);
        info_.sample_counts &= mask;
    }

    bool anisotropic = false;
    for (GLint i = 0, n = number(GL_NUM_EXTENSIONS); i < n; ++i) {
        const auto* e = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, GLuint(i)));
        anisotropic |= e && (!std::strcmp(e, "GL_EXT_texture_filter_anisotropic") || !std::strcmp(e, "GL_ARB_texture_filter_anisotropic"));
    }
    glCreateSamplers(kFilters, samplers_.data());
    const auto sampler = [&](Filter f, GLenum min, GLenum mag, GLenum wrap) {
        const GLuint s = samplers_[f];
        glSamplerParameteri(s, GL_TEXTURE_MIN_FILTER, GLint(min)); glSamplerParameteri(s, GL_TEXTURE_MAG_FILTER, GLint(mag));
        glSamplerParameteri(s, GL_TEXTURE_WRAP_S, GLint(wrap)); glSamplerParameteri(s, GL_TEXTURE_WRAP_T, GLint(wrap));
        return s;
    };
    glSamplerParameterf(sampler(kLinearWrap, GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR, GL_REPEAT), GL_TEXTURE_MAX_LOD, 0);
    glSamplerParameterf(sampler(kNearestWrap, GL_NEAREST_MIPMAP_NEAREST, GL_NEAREST, GL_REPEAT), GL_TEXTURE_MAX_LOD, 0);
    const GLuint sharp = sampler(kAnisotropicWrap, GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR, GL_REPEAT);
    if (anisotropic) glSamplerParameterf(sharp, GL_TEXTURE_MAX_ANISOTROPY, 16);
    sampler(kLinearClamp, GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR, GL_CLAMP_TO_EDGE);
    const GLuint shadow = sampler(kCompare, GL_LINEAR_MIPMAP_NEAREST, GL_LINEAR, GL_CLAMP_TO_BORDER);
    const float black[4] = {0, 0, 0, 1};
    glSamplerParameterfv(shadow, GL_TEXTURE_BORDER_COLOR, black);
    glSamplerParameteri(shadow, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glSamplerParameteri(shadow, GL_TEXTURE_COMPARE_FUNC, GL_GEQUAL);

    glCreateVertexArrays(1, &vertex_array_);    // shaders fetch vertices themselves; only the index buffer lives here
    glBindVertexArray(vertex_array_);
    for (Slot& s : slots_) glCreateQueries(GL_TIMESTAMP, kQueries, s.queries.data());
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glDisable(GL_DITHER);
    glEnable(GL_SCISSOR_TEST);
    glFrontFace(GL_CCW);                        // the engine's visible polygons, y pointing down
    glCullFace(GL_BACK);
    if (window_) set_vsync(r.vsync);
    if (!ensure(no_shadows_, {1, 1, Format::Depth32f, kSampled})) { error = "not enough video memory"; return false; }
    return true;
}
OpenGLDevice::~OpenGLDevice() {
    if (!context_) return;
    context_->activate();
    release(no_shadows_);
    for (Slot& s : slots_) {
        for (Buffer& b : s.chunks) glDeleteBuffers(1, &b.id);
        glDeleteQueries(kQueries, s.queries.data());
        if (s.done) glDeleteSync(s.done);
    }
    for (const auto& p : programs_) glDeleteProgram(p->id);
    for (const Framebuffer& f : framebuffers_) glDeleteFramebuffers(1, &f.id);
    glDeleteBuffers(1, &vertices_.id);
    glDeleteBuffers(1, &indices_.id);
    glDeleteSamplers(kFilters, samplers_.data());
    glDeleteVertexArrays(1, &vertex_array_);
}

void OpenGLDevice::collect_times(Slot& s) {     // of a slot whose work is done
    if (s.names.size() < 2) return;
    std::array<uint64_t, kQueries> t;
    for (size_t i = 0; i < s.names.size(); ++i) { GLuint64 v = 0; glGetQueryObjectui64v(s.queries[i], GL_QUERY_RESULT, &v); t[i] = v; }
    times_.collect(s.names, {t.data(), s.names.size()}, ~0ull, 1e-6);
    s.names.clear();
}
bool OpenGLDevice::begin() {
    if (lost_) return false;
    context_->activate();
    slot_ = (slot_ + 1) % kFramesInFlight;
    Slot& s = now();
    if (s.done) {
        const GLenum r = glClientWaitSync(s.done, GL_SYNC_FLUSH_COMMANDS_BIT, 10'000'000'000);
        glDeleteSync(s.done);
        s.done = nullptr;
        if (r == GL_TIMEOUT_EXPIRED || r == GL_WAIT_FAILED) {
            log::error(Cat::Renderer, "the GPU did not finish a frame within 10 s");
            lost_ = true;
            return false;
        }
        collect_times(s);
    }
    s.names.clear();
    s.chunk = s.used = 0;
    picture_ = ~0u;
    timestamp("");
    return true;
}

// ------------------------------------------------------------------------------------------------ memory

bool OpenGLDevice::make_buffer(Buffer& b, size_t bytes, bool mapped) {
    constexpr GLbitfield kMap = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
    glCreateBuffers(1, &b.id);
    while (glGetError() != GL_NO_ERROR) {}
    glNamedBufferStorage(b.id, GLsizeiptr(bytes), nullptr, mapped ? kMap : 0);
    if (glGetError() != GL_NO_ERROR) { log::error(Cat::Renderer, "no memory for a buffer of {} bytes", bytes); return false; }
    if (mapped) b.data = static_cast<std::byte*>(glMapNamedBufferRange(b.id, 0, GLsizeiptr(bytes), kMap));
    b.size = bytes;
    memory_ += bytes;
    return !mapped || b.data;
}
Slice OpenGLDevice::reserve(size_t bytes) {
    Slot& s = now();
    bytes = std::max<size_t>((bytes + 15) & ~size_t(15), 16);
    for (;; ++s.chunk, s.used = 0) {
        if (s.chunk == s.chunks.size()) {
            Buffer b;
            if (!make_buffer(b, std::max(kChunk, bytes), true)) return {};
            s.chunks.push_back(b);
        }
        const Buffer& b = s.chunks[s.chunk];
        const size_t at = (s.used + alignment_ - 1) / alignment_ * alignment_;
        if (at + bytes > b.size) continue;
        s.used = at + bytes;
        return {b.id, at, bytes, b.data + at};
    }
}
bool OpenGLDevice::ensure(Image& i, const ImageInfo& w) {
    if (i && i.width == w.width && i.height == w.height && i.format == w.format && i.samples == w.samples && i.levels == w.levels) return true;
    release(i);
    context_->activate();
    const FormatInfo f = info_of(w.format);
    Texture t;
    t.format = f.internal;
    t.bytes = uint64_t(w.width) * w.height * f.bytes * w.samples * (w.levels > 1 ? 4 : 3) / 3;
    while (glGetError() != GL_NO_ERROR) {}
    if (w.samples > 1) {
        glCreateTextures(GL_TEXTURE_2D_MULTISAMPLE, 1, &t.id);
        glTextureStorage2DMultisample(t.id, GLsizei(w.samples), f.internal, GLsizei(w.width), GLsizei(w.height), GL_TRUE);
    } else {
        glCreateTextures(GL_TEXTURE_2D, 1, &t.id);
        glTextureStorage2D(t.id, GLsizei(w.levels), f.internal, GLsizei(w.width), GLsizei(w.height));
    }
    if (const GLenum e = glGetError(); e != GL_NO_ERROR) {
        log::error(Cat::Renderer, "no image of {}x{} (error 0x{:x})", w.width, w.height, e);
        glDeleteTextures(1, &t.id);
        return false;
    }
    if (w.level_views) for (uint32_t l = 0; l < w.levels; ++l) {
        glGenTextures(1, &t.level[l]);
        glTextureView(t.level[l], GL_TEXTURE_2D, t.id, f.internal, l, 1, 0, 1);
    }
    memory_ += t.bytes;
    i = {new Texture(t), w.width, w.height, w.levels, w.samples, w.format};
    return true;
}
void OpenGLDevice::release(Image& i) {
    Texture* t = native(&i);
    i = {};
    if (!t) return;
    context_->activate();
    std::erase_if(framebuffers_, [&](const Framebuffer& f) {
        if (!std::ranges::contains(f.images, t->id)) return false;
        glDeleteFramebuffers(1, &f.id);
        return true;
    });
    glDeleteTextures(GLsizei(t->level.size()), t->level.data());
    glDeleteTextures(1, &t->plain);
    glDeleteTextures(1, &t->id);
    memory_ -= t->bytes;
    delete t;
}
bool OpenGLDevice::upload_picture(Image& out, const uint32_t* rgba, uint32_t w, uint32_t h, bool mips) {
    const uint32_t levels = mips ? uint32_t(std::bit_width(std::max(w, h))) : 1;
    release(out);
    Texture t;
    t.format = GL_SRGB8_ALPHA8;
    t.bytes = uint64_t(w) * h * 16 / 3;
    glCreateTextures(GL_TEXTURE_2D, 1, &t.id);
    glTextureStorage2D(t.id, GLsizei(levels), GL_SRGB8_ALPHA8, GLsizei(w), GLsizei(h));
    glTextureSubImage2D(t.id, 0, 0, 0, GLsizei(w), GLsizei(h), GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    if (levels > 1) glGenerateTextureMipmap(t.id); // filters sRGB in linear light
    glGenTextures(1, &t.plain);
    glTextureView(t.plain, GL_TEXTURE_2D, t.id, GL_RGBA8, 0, levels, 0, 1);
    memory_ += t.bytes;
    out = {new Texture(t), w, h, levels, 1, Format::Rgba8};
    return true;
}
bool OpenGLDevice::set_frame_data(const FrameData& d) {
    const Slice globals = stream(d.globals), draws = stream(d.draws), cameras = stream(d.cameras), particles = stream(d.particles), tl = stream(d.tl_vertices, d.tl_vertices_more), sprites = stream(d.sprites);
    tl_indices_ = stream(d.tl_indices);
    for (const Slice* s : {&globals, &draws, &cameras, &particles, &tl, &sprites, static_cast<const Slice*>(&tl_indices_)}) if (!s->data) return false;
    const auto use = [](GLenum kind, GLuint binding, const Slice& s) { glBindBufferRange(kind, binding, s.buffer, GLintptr(s.offset), GLsizeiptr(s.size)); };
    use(GL_UNIFORM_BUFFER, 0, globals);
    use(GL_SHADER_STORAGE_BUFFER, 1, {vertices_.id, 0, vertices_.size, nullptr});
    use(GL_SHADER_STORAGE_BUFFER, 3, draws);
    use(GL_SHADER_STORAGE_BUFFER, 4, cameras);
    use(GL_SHADER_STORAGE_BUFFER, 5, particles);
    use(GL_SHADER_STORAGE_BUFFER, 8, tl);
    use(GL_SHADER_STORAGE_BUFFER, 11, sprites);
    return true;
}

// ------------------------------------------------------------------------------------------------ passes

OpenGLDevice::Program* OpenGLDevice::program(Shader first, Shader second) {
    for (const auto& p : programs_) if (p->first == first && p->second == second) return p->id ? p.get() : nullptr;
    const GLuint id = link(first, second);
    programs_.push_back(std::make_unique<Program>(Program{first, second, id, id ? glGetUniformLocation(id, "first_instance") : -1, 0}));
    return id ? programs_.back().get() : nullptr;
}
GLuint OpenGLDevice::framebuffer(GLuint color0, GLuint color1, GLuint depth) {
    const std::array images{color0, color1, depth};
    for (const Framebuffer& f : framebuffers_) if (f.images == images) return f.id;
    GLuint id = 0;
    glCreateFramebuffers(1, &id);
    if (color0) glNamedFramebufferTexture(id, GL_COLOR_ATTACHMENT0, color0, 0);
    if (color1) glNamedFramebufferTexture(id, GL_COLOR_ATTACHMENT1, color1, 0);
    if (depth) glNamedFramebufferTexture(id, GL_DEPTH_ATTACHMENT, depth, 0);
    const GLenum buffers[] = {GLenum(color0 ? GL_COLOR_ATTACHMENT0 : GL_NONE), GL_COLOR_ATTACHMENT1};
    glNamedFramebufferDrawBuffers(id, color1 ? 2 : 1, buffers);
    if (const GLenum s = glCheckNamedFramebufferStatus(id, GL_DRAW_FRAMEBUFFER); s != GL_FRAMEBUFFER_COMPLETE) log::error(Cat::Renderer, "a framebuffer is incomplete (0x{:x})", s);
    framebuffers_.push_back({images, id});
    return id;
}
void OpenGLDevice::sample(GLuint unit, const Source& s) {
    const Texture* t = native(s.image);
    if (!t) return;
    glBindTextureUnit(unit, s.level < 0 ? t->id : t->level[size_t(s.level)]);
    glBindSampler(unit, s.image->samples > 1 ? 0 : samplers_[s.sampling == Sampling::Tiled ? kAnisotropicWrap : kLinearClamp]);
    if (s.sampling == Sampling::Compare) {      // a shader that has a shadow map needs one, even when it does not look at it
        glBindTextureUnit(kShadowUnit, s.image->format == Format::Depth32f ? t->id : native(&no_shadows_)->id);
        glBindSampler(kShadowUnit, samplers_[kCompare]);
    }
}
void OpenGLDevice::bind_images(std::initializer_list<Source> images) {
    GLuint unit = 0;
    for (const Source& s : images) sample(unit++, s);
}
void OpenGLDevice::push(std::span<const std::byte> p) {
    const Slice s = reserve(128);               // more than any block, so that rounding its size up never leaves the range
    if (!s.data) return;
    std::memcpy(s.data, p.data(), p.size());
    glBindBufferRange(GL_UNIFORM_BUFFER, 1, s.buffer, GLintptr(s.offset), GLsizeiptr(s.size));
}
void OpenGLDevice::compute(const char* name, Shader shader, std::initializer_list<Source> sampled, std::initializer_list<Source> storage, uint32_t width, uint32_t height, std::span<const std::byte> constants) {
    program_ = program(shader, Shader::Count);
    if (!program_) return;
    settle();
    glUseProgram(program_->id);
    bind_images(sampled);
    GLuint unit = 0;
    for (const Source& s : storage) {
        if (const Texture* t = native(s.image)) glBindImageTexture(unit, t->id, std::max(s.level, 0), GL_FALSE, 0, GL_WRITE_ONLY, t->format);
        ++unit;
    }
    push(constants);
    glDispatchCompute((width + 7) / 8, (height + 7) / 8, 1);
    written_ = true;
    if (name) timestamp(name);
}
void OpenGLDevice::begin_rendering(std::initializer_list<ColorTarget> colors, const DepthTarget& depth, uint32_t width, uint32_t height) {
    settle();
    written_ = false;
    width_ = width;
    height_ = height;
    GLuint ids[2]{};
    size_t n = 0;
    bool window = false;
    for (const ColorTarget& c : colors) {
        window |= c.image->format == Format::Window;
        if (!window) ids[n] = native(c.image)->id;
        if (c.resolve) resolve_to_ = framebuffer(native(c.resolve)->id, 0, 0);
        ++n;
    }
    drawing_ = window ? 0 : framebuffer(ids[0], ids[1], depth.image ? native(depth.image)->id : 0);
    glBindFramebuffer(GL_FRAMEBUFFER, drawing_);
    glClipControl(window ? GL_UPPER_LEFT : GL_LOWER_LEFT, GL_ZERO_TO_ONE);
    viewport(0, 0, float(width), float(height));
    GLint i = 0;
    for (const ColorTarget& c : colors) { if (c.clear) glClearNamedFramebufferfv(drawing_, GL_COLOR, i, c.color.data()); ++i; }
    if (depth.image && depth.clear) { glDepthMask(GL_TRUE); glClearNamedFramebufferfv(drawing_, GL_DEPTH, 0, &depth.value); }
}
bool OpenGLDevice::bind(const PipelineKey& k) {
    program_ = program(k.vertex, k.fragment);
    if (!program_) return false;
    glUseProgram(program_->id);
    enable(GL_BLEND, k.blend);
    // Alpha is "how much of what lies below shows through"; opaque draws replace it by 0.
    glBlendFuncSeparate(blend_factor(k.src), blend_factor(k.dst), GL_ZERO, k.alpha_keep == 2 ? GLenum(GL_ONE_MINUS_SRC_ALPHA) : k.alpha_keep && (k.dst == 5 || k.dst == 6) ? blend_factor(k.dst) : GLenum(GL_ONE));
    enable(GL_POLYGON_OFFSET_FILL, k.depth_bias);
    enable(GL_POLYGON_OFFSET_LINE, k.depth_bias);
    glPolygonMode(GL_FRONT_AND_BACK, k.wire ? GL_LINE : GL_FILL);
    return true;
}
} // namespace
} // namespace axy::render::opengl

namespace axy::render {
std::unique_ptr<Device> make_opengl_device(const BackendRequest& r, std::string& error) {
    auto d = std::make_unique<opengl::OpenGLDevice>();
    if (!d->init(r, error)) return nullptr;
    return d;
}
} // namespace axy::render
