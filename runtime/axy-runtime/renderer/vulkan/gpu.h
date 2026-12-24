#pragma once
// Everything about Vulkan that is not a rendering technique: device, memory, frames in flight, barriers, descriptors,
// pipelines and timestamps. Single queue, single thread.
#include <array>
#include <initializer_list>
#include <span>
#include <string>
#include <vector>
#include "common/device.h"
#include "vulkan/api.h"
#include "vulkan/shaders.h"

namespace axy::render::vulkan {
constexpr uint32_t kSlots = kFramesInFlight;
constexpr uint32_t kTextureViews = kPictures * 2; // descriptor table: two views (plain, sRGB) per picture
constexpr uint32_t kSampledImages = 10, kStorageImages = 4;

struct Image {
    VkImage image = VK_NULL_HANDLE;
    VmaAllocation memory = nullptr;             // null for swapchain images
    VkImageView view = VK_NULL_HANDLE, plain = VK_NULL_HANDLE;
    std::array<VkImageView, 12> level{};        // single mip levels, when asked for
    VkFormat format = VK_FORMAT_UNDEFINED;
    uint32_t width = 0, height = 0, levels = 1;
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
    VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    VkDeviceSize bytes = 0;
    // Tracked state of the whole image
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkPipelineStageFlags2 stages = 0;
    VkAccessFlags2 access = 0;
    bool written = false;
    explicit operator bool() const { return image != VK_NULL_HANDLE; }
};
struct NewImage {
    uint32_t width, height;
    VkFormat format;
    VkImageUsageFlags usage;
    uint32_t levels = 1;
    VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT;
    bool level_views = false, plain_view = false;
};
VkFormat vulkan_format(Format);                  // not for Format::Window
struct Buffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VmaAllocation memory = nullptr;
    std::byte* data = nullptr;                  // persistently mapped, or null
    VkDeviceSize size = 0;
    VkDeviceAddress address = 0;
};
struct Slice { VkBuffer buffer = VK_NULL_HANDLE; VkDeviceSize offset = 0, size = 0; std::byte* data = nullptr; VkDeviceAddress address = 0; };

inline Image* native(const render::Image* i) { return i ? static_cast<Image*>(i->impl) : nullptr; }

class Gpu {
public:
    ~Gpu();
    bool init(SDL_Window* window, std::string& error);

    // Frames. begin() waits for the slot's previous use. After a false return check lost().
    bool begin();
    bool submit(VkSemaphore wait, VkSemaphore signal);
    bool wait_idle_slot();                      // waits for the frame submitted last
    void wait_idle();
    bool lost() const { return lost_; }
    void lose() { lost_ = true; }
    bool check(VkResult, const char* what);     // logs failures; remembers a lost device
    VkCommandBuffer cmd() const { return slots_[slot_].cmd; }
    uint32_t slot() const { return slot_; }

    // Memory
    bool make_image(Image&, const NewImage&);
    bool make_buffer(Buffer&, VkDeviceSize, VkBufferUsageFlags, bool host_visible, VkDeviceSize alignment = 0);
    void retire(Image&);                        // destroyed when no frame uses it any more
    void retire(Buffer&);
    void retire(VkAccelerationStructureKHR&);
    Slice stream(VkDeviceSize bytes, VkDeviceSize alignment = 16); // host memory valid for this frame
    uint64_t memory_in_use() const;

    // Barriers are collected and issued together by flush().
    void use(Image&, VkImageLayout, VkPipelineStageFlags2, VkAccessFlags2, bool discard = false);
    void use(const Buffer&, VkPipelineStageFlags2 from, VkAccessFlags2 wrote, VkPipelineStageFlags2 to, VkAccessFlags2 reads);
    void flush();
    void sample(Image& i, VkPipelineStageFlags2 stage = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT) {
        use(i, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, stage, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    }

    // Passes. Set 0 is the frame set, set 1 holds the images of the pass.
    void bind_images(VkPipelineBindPoint, std::initializer_list<Source> sampled, std::initializer_list<Source> storage = {});
    void push(std::span<const std::byte> p) { vkCmdPushConstants(cmd(), layout_, VK_SHADER_STAGE_ALL, 0, uint32_t(p.size()), p.data()); }
    void compute(const char* name, Shader s, std::initializer_list<Source> sampled, std::initializer_list<Source> storage, uint32_t width, uint32_t height, std::span<const std::byte> p) {
        if (!start_compute(s, sampled, storage)) return;
        push(p);
        vkCmdDispatch(cmd(), (width + 7) / 8, (height + 7) / 8, 1);
        if (name) timestamp(name);
    }
    bool start_compute(Shader s, std::initializer_list<Source> sampled, std::initializer_list<Source> storage) { return start(VK_PIPELINE_BIND_POINT_COMPUTE, s, sampled, storage); }
    // A ray tracing pass, with whichever way the device offers. `query` is the compute shader, `raygen` its twin.
    void trace(const char* name, Shader query, Shader raygen, std::initializer_list<Source> sampled, std::initializer_list<Source> storage, uint32_t width, uint32_t height, std::span<const std::byte> p) {
        if (ray_query) { compute(name, query, sampled, storage, width, height, p); return; }
        if (!start(VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR, raygen, sampled, storage)) return;
        push(p);
        launch(raygen, width, height);
        timestamp(name);
    }
    void begin_rendering(std::initializer_list<ColorTarget>, const DepthTarget&, uint32_t width, uint32_t height);
    void end_rendering() { vkCmdEndRendering(cmd()); }
    void viewport(float x, float y, float w, float h);
    bool bind(const PipelineKey&);              // graphics
    bool ready(const PipelineKey& k) { return pipeline(k) != VK_NULL_HANDLE; }
    bool ready(Shader compute);
    size_t pipelines_made() const { return made_pipelines_; }
    void timestamp(const char* name);           // the time since the previous one belongs to `name`

    VkDescriptorSet frame_set() const { return slots_[slot_].set; }
    VkPipelineLayout pipeline_layout() const { return layout_; }

    VkInstance vk_instance = VK_NULL_HANDLE;
    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t family = 0;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VmaAllocator allocator = nullptr;
    VkPhysicalDeviceProperties properties{};
    std::string device_name, driver_name;
    bool ray_query = false, ray_pipeline = false; // ways to trace rays; the second one is only used without the first
    bool can_trace() const { return ray_query || ray_pipeline; }
    VkPipelineStageFlags2 ray_stage = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    VkAccelerationStructureKHR world = VK_NULL_HANDLE; // bound with every pass set while it is not null
    bool lines = false;                         // the edges of triangles can be drawn
    bool present_wait = false;                  // VK_KHR_present_wait and VK_KHR_present_id are on
    uint32_t scratch_alignment = 256;
    VkSampleCountFlags sample_counts = 1;
    VkFormat window_format = VK_FORMAT_UNDEFINED; // what Format::Window stands for
    PassTimes times;                            // of a recent frame

private:
    struct Slot {
        VkCommandPool pool = VK_NULL_HANDLE;
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        VkFence done = VK_NULL_HANDLE;
        VkQueryPool queries = VK_NULL_HANDLE;
        std::vector<const char*> names;
        VkDescriptorSet set = VK_NULL_HANDLE;
        std::vector<VkDescriptorPool> pools;    // pass sets
        size_t set_pool = 0;                    // index into pools
        uint32_t left = 0;
        std::vector<Buffer> chunks;             // stream memory; the last one in use is filled first
        size_t chunk = 0;
        VkDeviceSize used = 0;
        bool submitted = false;
        std::vector<Image> images;              // garbage
        std::vector<Buffer> buffers;
        std::vector<VkAccelerationStructureKHR> structures;
    };
    bool pick(std::string& error);
    bool create_device(std::string& error);
    bool create_objects(std::string& error);
    void load_cache();
    void save_cache();
    void recycle(Slot&);
    void collect_times(Slot&);
    void destroy(Image&);
    void destroy(Buffer&);
    VkShaderModule module(Shader);
    struct Pipeline { VkPipeline pipeline = VK_NULL_HANDLE; Buffer table; };
    VkPipeline pipeline(const PipelineKey&);
    bool make(Pipeline&, Shader, bool rays);
    bool start(VkPipelineBindPoint, Shader, std::initializer_list<Source> sampled, std::initializer_list<Source> storage);
    void launch(Shader raygen, uint32_t width, uint32_t height);
    bool make_ray_pipeline(Pipeline&, Shader raygen);
    Slot& now() { return slots_[slot_]; }

    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout frame_layout_ = VK_NULL_HANDLE, pass_layout_ = VK_NULL_HANDLE;
    VkDescriptorPool frame_pool_ = VK_NULL_HANDLE;
    std::array<VkSampler, 7> samplers_{};
    std::array<Slot, kSlots> slots_;
    uint32_t slot_ = 0;
    std::vector<VkImageMemoryBarrier2> image_barriers_;
    std::vector<VkMemoryBarrier2> memory_barriers_;
    struct Made { PipelineKey key; VkFormat window; VkPipeline pipeline; };
    std::vector<Made> pipelines_;
    std::array<Pipeline, size_t(Shader::Count)> compute_{}; // compute and ray tracing pipelines
    uint32_t handle_size_ = 0, handle_stride_ = 0;
    std::array<VkShaderModule, size_t(Shader::Count)> modules_{};
    VkPipelineCache cache_ = VK_NULL_HANDLE;
    size_t cached_pipelines_ = 0, made_pipelines_ = 0;
    uint32_t timestamp_bits_ = 0;
    bool lost_ = false;
};
} // namespace axy::render::vulkan
