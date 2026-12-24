#pragma once
// What the frame renderer needs from a graphics API. Conventions for both implementations: rows of a picture run from the
// top, clip space has y pointing down and depth 0..1, visible faces are those of the engine (see draw state). A device is
// used from one thread and records or executes in call order.
#include <array>
#include <initializer_list>
#include <span>
#include <memory>
#include <string>
#include "common/mesh.h"
#include "common/shaders.h"
#include "renderer/renderer.h"

namespace axy::render {
struct Prepared;
struct DrawData;
constexpr uint32_t kPictures = 128;             // slots of the picture table
constexpr uint32_t kFramesInFlight = 2;         // the CPU may be this many frames ahead

enum class Format : uint8_t { None, Rgba8, Rgb10A2, Rgba16f, R11G11B10f, Rg16f, Rg32f, R32f, R16f, Rg8, R8, Depth32f, Window /* of the target of this frame */ };
enum Usage : uint8_t { kSampled = 1, kStorage = 2, kTarget = 4 /* colour or depth */, kReadBack = 8 };

struct ImageInfo {
    uint32_t width, height;
    Format format;
    uint8_t usage;
    uint32_t levels = 1, samples = 1;
    bool level_views = false;                   // single levels are read or written
};
struct Image {                                  // a handle; the device owns what `impl` points to until release()
    void* impl = nullptr;
    uint32_t width = 0, height = 0, levels = 1, samples = 1;
    Format format = Format::None;
    explicit operator bool() const { return impl != nullptr; }
};

enum class Sampling : uint8_t { Clamp, Tiled, Compare /* additionally readable as a shadow map */ };
struct Source { Image* image; int level = -1; Sampling sampling = Sampling::Clamp; };

struct PipelineKey {                            // everything about a graphics pipeline that is not dynamic state
    Shader vertex, fragment;                    // fragment Shader::Count: depth only
    uint8_t color_count = 0, samples = 1;
    uint8_t blend = 0, src = 2, dst = 1;        // D3DBLEND factors for colour
    uint8_t alpha_keep = 0;                     // interface layer, destination alpha: 1 = follows the blend mode, 2 = *= (1 - source alpha)
    uint8_t depth_bias = 0;
    uint8_t wire = 0;                           // edges of the triangles only, where DeviceInfo::lines
    Format color[2]{};
    Format depth = Format::None;
    bool operator==(const PipelineKey&) const = default;
};
struct ColorTarget { Image* image; bool clear = false; std::array<float, 4> color{}; Image* resolve = nullptr; bool discard = false; /* contents not needed afterwards */ };
struct DepthTarget { Image* image = nullptr; bool clear = false; float value = 0; bool discard = false; };

struct FrameData {                              // copied; valid for the frame being recorded
    std::span<const std::byte> globals, draws, cameras, particles, tl_vertices, tl_vertices_more, tl_indices, sprites;
};
enum class Indices : uint8_t { Meshes /* 32 bit, whole geometry buffer */, Transformed /* 16 bit, FrameData::tl_indices */ };

struct DeviceInfo {
    std::string backend, name, driver;
    bool discrete = false, can_trace = false;
    bool lines = true;                          // can draw the edges of triangles
    std::string tracing;                        // which way, for the log
    uint32_t sample_counts = 1;                 // bit mask
    uint32_t max_size = 4096;
};

class Device {
public:
    virtual ~Device() = default;
    const DeviceInfo& info() const { return info_; }

    // Frames. begin() waits until the slot used two frames ago is free. False: nothing can be drawn now, or lost().
    virtual bool begin() = 0;
    virtual bool submit() = 0;
    virtual bool finish() = 0;                  // waits for the frame submitted last
    virtual bool lost() const = 0;
    virtual void lose() = 0;                    // for tests
    virtual void wait_idle() = 0;
    virtual uint32_t messages() const = 0;      // problems the validation layer or debug context reported

    // The window. acquire() returns the image to draw into, or null while nothing can be shown.
    virtual void set_vsync(bool) = 0;
    virtual void set_low_latency(bool) = 0;     // present() waits until the picture is shown
    virtual void set_hdr(bool wanted, float peak_nits) = 0;
    virtual bool hdr() const = 0;
    virtual Image* acquire() = 0;
    virtual bool present() = 0;                 // submits the frame as well

    // Images. ensure() keeps an image that already fits. Released memory lives on until no frame uses it.
    virtual bool ensure(Image&, const ImageInfo&) = 0;
    virtual void release(Image&) = 0;
    // sRGB picture with all mip levels, filtered in linear light; readable as linear colour and as stored values.
    virtual bool upload_picture(Image&, const uint32_t* rgba, uint32_t width, uint32_t height, bool mips) = 0;
    // One level of a sampled image of format Rgba8, Rg8 or R8.
    virtual bool upload(Image&, uint32_t level, const void* data, size_t bytes) = 0;
    virtual void copy_back(Image&) = 0;         // the last command of a frame; Rgba8 only
    virtual bool take_copy(uint32_t* rgba) = 0; // after finish(): what copy_back() copied

    // Geometry: two large buffers whose ranges common/geometry.h hands out.
    virtual bool make_geometry(size_t vertex_bytes, size_t index_bytes) = 0;
    virtual void write_geometry(bool vertices, size_t offset, const void* data, size_t bytes) = 0;
    virtual void geometry_written() = 0;        // everything written so far may be drawn
    virtual void set_pictures(std::span<Image* const> slots, uint64_t version) = 0; // table that shaders index
    virtual bool set_frame_data(const FrameData&) = 0;
    virtual bool build_world(const Prepared&, std::span<const DrawData>, uint64_t /*tick*/) { return false; } // for tracing rays; false: nothing to trace

    // Passes
    virtual void compute(const char* name, Shader, std::initializer_list<Source> sampled, std::initializer_list<Source> storage, uint32_t width, uint32_t height, std::span<const std::byte> push) = 0;
    virtual void trace(const char*, Shader, Shader, std::initializer_list<Source>, std::initializer_list<Source>, uint32_t, uint32_t, std::span<const std::byte>) {}
    virtual void begin_rendering(std::initializer_list<ColorTarget>, const DepthTarget&, uint32_t width, uint32_t height) = 0;
    virtual void end_rendering() = 0;
    virtual void prepare(std::initializer_list<Source>) = 0; // before begin_rendering: images that bind_images will use
    virtual void bind_images(std::initializer_list<Source>) = 0;
    virtual bool bind(const PipelineKey&) = 0;
    // Makes pipelines ahead of their first use, so that nothing stalls when an effect appears for the first time.
    virtual void warm_up(std::span<const PipelineKey>, std::span<const Shader> compute) = 0;
    virtual uint32_t pipelines_made() const = 0;
    virtual uint32_t structures_built() const { return 0; } // acceleration structures of objects, in the last build_world()
    virtual void push(std::span<const std::byte>) = 0; // after bind()
    virtual void picture(uint32_t slot, int sampler) = 0; // the picture of the next draws; sampler as in shaders/common.glsl
    virtual void viewport(float x, float y, float w, float h) = 0;
    virtual void cull(bool back_faces) = 0;
    virtual void depth_state(bool test, bool write, uint8_t d3d_compare, bool reversed) = 0; // D3DCMP; reversed: near is 1
    virtual void depth_bias(float slope) = 0;
    virtual void clear(const float* color, const float* depth, uint32_t width, uint32_t height) = 0; // null: untouched
    virtual void draw_indexed(Indices, uint32_t count, uint32_t first, uint32_t base_vertex, uint32_t instance) = 0;
    virtual void draw(uint32_t vertices, uint32_t instances, uint32_t first_vertex, uint32_t first_instance) = 0;
    virtual void timestamp(const char* name) = 0; // the time since the previous one belongs to `name`

    // Times of a recent frame, and memory in use.
    virtual const std::vector<PassTime>& passes() const = 0;
    virtual float gpu_ms() const = 0;
    virtual uint64_t memory_in_use() const = 0;

    template <class P> static std::span<const std::byte> bytes(const P& p) { static_assert(sizeof(P) <= 128); return std::as_bytes(std::span(&p, 1)); }

protected:
    DeviceInfo info_;
};

// Turns the timestamps of one frame into pass times; passes of the same name add up.
class PassTimes {
public:
    void collect(std::span<const char* const> names, std::span<const uint64_t> ticks, uint64_t mask, double ms_per_tick);
    const std::vector<PassTime>& passes() const { return passes_; }
    float total() const { return total_; }

private:
    std::vector<PassTime> passes_;
    float total_ = 0;
};
} // namespace axy::render
