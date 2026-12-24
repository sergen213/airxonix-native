#include <algorithm>
#include <cstring>
#include "common/scene_data.h"
#include "renderer/backend.h"
#include "vulkan/raytracing.h"
#include "vulkan/swapchain.h"

namespace axy::render::vulkan {
namespace {
VkCompareOp compare(uint8_t d3d, bool reversed) {
    switch (d3d) {
    case 1: return VK_COMPARE_OP_NEVER;
    case 2: return reversed ? VK_COMPARE_OP_GREATER : VK_COMPARE_OP_LESS;
    case 3: return VK_COMPARE_OP_EQUAL;
    case 4: return reversed ? VK_COMPARE_OP_GREATER_OR_EQUAL : VK_COMPARE_OP_LESS_OR_EQUAL;
    case 5: return reversed ? VK_COMPARE_OP_LESS : VK_COMPARE_OP_GREATER;
    case 6: return VK_COMPARE_OP_NOT_EQUAL;
    case 7: return reversed ? VK_COMPARE_OP_LESS_OR_EQUAL : VK_COMPARE_OP_GREATER_OR_EQUAL;
    default: return VK_COMPARE_OP_ALWAYS;
    }
}

class VulkanDevice final : public Device {
public:
    bool init(const BackendRequest& r, std::string& error) {
        if (!gpu_.init(r.window, error)) return false;
        if (r.window) swapchain_ = std::make_unique<Swapchain>(gpu_, r.window, r.vsync);
        info_ = {.backend = "vulkan", .name = gpu_.device_name, .driver = gpu_.driver_name, .discrete = gpu_.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU, .can_trace = gpu_.can_trace(), .lines = gpu_.lines,
                 .tracing = gpu_.ray_query ? "ray query" : gpu_.ray_pipeline ? "ray tracing pipeline" : "", .sample_counts = gpu_.sample_counts, .max_size = gpu_.properties.limits.maxImageDimension2D};
        return true;
    }
    ~VulkanDevice() override {
        if (gpu_.device) gpu_.wait_idle();
        gpu_.world = VK_NULL_HANDLE;
        rays_.reset();
        swapchain_.reset();
        gpu_.retire(vertices_); gpu_.retire(indices_); gpu_.retire(copy_);
    }

    bool begin() override {
        bound_ = kNone;
        gpu_.world = VK_NULL_HANDLE;
        return gpu_.begin();
    }
    bool submit() override { return gpu_.submit(VK_NULL_HANDLE, VK_NULL_HANDLE); }
    bool finish() override { return gpu_.wait_idle_slot(); }
    bool lost() const override { return gpu_.lost(); }
    void lose() override { gpu_.lose(); }
    void wait_idle() override { gpu_.wait_idle(); }
    uint32_t messages() const override { return validation_messages(); }

    void set_vsync(bool on) override { if (swapchain_) swapchain_->set_vsync(on); }
    void set_low_latency(bool on) override { if (swapchain_) swapchain_->set_low_latency(on); }
    void set_hdr(bool on, float peak) override { if (swapchain_) swapchain_->set_hdr(on, peak); }
    bool hdr() const override { return swapchain_ && swapchain_->hdr(); }
    render::Image* acquire() override {
        Image* i = swapchain_ ? swapchain_->acquire() : nullptr;
        if (!i) return nullptr;
        window_ = {i, i->width, i->height, 1, 1, Format::Window};
        return &window_;
    }
    bool present() override { return swapchain_->present(); }

    bool ensure(render::Image& i, const ImageInfo& w) override {
        if (i && i.width == w.width && i.height == w.height && i.format == w.format && i.samples == w.samples && i.levels == w.levels) return true;
        release(i);
        VkImageUsageFlags usage = 0;
        if (w.usage & kSampled) usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
        if (w.usage & kStorage) usage |= VK_IMAGE_USAGE_STORAGE_BIT;
        if (w.usage & kTarget) usage |= w.format == Format::Depth32f ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        if (w.usage & kReadBack) usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        if (w.usage == kSampled) usage |= VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        return adopt(i, {w.width, w.height, vulkan_format(w.format), usage, w.levels, VkSampleCountFlagBits(w.samples), w.level_views}, w.format);
    }
    void release(render::Image& i) override {
        if (Image* n = native(&i)) { gpu_.retire(*n); delete n; }
        i = {};
    }
    bool upload_picture(render::Image& out, const uint32_t* rgba, uint32_t width, uint32_t height, bool mips) override;
    bool upload(render::Image& i, uint32_t level, const void* data, size_t bytes) override {
        const Slice s = gpu_.stream(bytes);
        if (!s.data) return false;
        std::memcpy(s.data, data, bytes);
        Image& n = *native(&i);
        gpu_.use(n, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        gpu_.flush();
        const VkBufferImageCopy region{s.offset, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1}, {0, 0, 0}, {std::max(i.width >> level, 1u), std::max(i.height >> level, 1u), 1}};
        vkCmdCopyBufferToImage(gpu_.cmd(), s.buffer, n.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
        return true;
    }
    void copy_back(render::Image& i) override {
        Image& n = *native(&i);
        gpu_.retire(copy_);
        if (!gpu_.make_buffer(copy_, VkDeviceSize(i.width) * i.height * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true)) return;
        gpu_.use(n, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        gpu_.flush();
        const VkBufferImageCopy region{0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {i.width, i.height, 1}};
        vkCmdCopyImageToBuffer(gpu_.cmd(), n.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, copy_.buffer, 1, &region);
        gpu_.use(copy_, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
    }
    bool take_copy(uint32_t* rgba) override {
        if (!copy_.data) return false;
        vmaInvalidateAllocation(gpu_.allocator, copy_.memory, 0, VK_WHOLE_SIZE);
        std::memcpy(rgba, copy_.data, copy_.size);
        gpu_.retire(copy_);                     // into the slot just finished; freed when it is used again
        return true;
    }

    bool make_geometry(size_t vertex_bytes, size_t index_bytes) override {
        VkBufferUsageFlags usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        if (gpu_.can_trace()) usage |= VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
        if (!gpu_.make_buffer(vertices_, vertex_bytes, usage, false) || !gpu_.make_buffer(indices_, index_bytes, usage | VK_BUFFER_USAGE_INDEX_BUFFER_BIT, false)) return false;
        if (gpu_.can_trace()) rays_ = std::make_unique<RayTracing>(gpu_, vertices_, indices_);
        return true;
    }
    void write_geometry(bool vertices, size_t offset, const void* data, size_t bytes) override {
        const Slice s = gpu_.stream(bytes);
        if (!s.data) return;
        std::memcpy(s.data, data, bytes);
        const VkBufferCopy region{s.offset, offset, bytes};
        vkCmdCopyBuffer(gpu_.cmd(), s.buffer, vertices ? vertices_.buffer : indices_.buffer, 1, &region);
    }
    void geometry_written() override {
        gpu_.use(vertices_, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                 VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_INDEX_READ_BIT | (gpu_.can_trace() ? VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR : 0));
    }
    void set_pictures(std::span<render::Image* const> slots, uint64_t version) override {
        std::ranges::copy(slots, pictures_.begin());
        version_ = version;
    }
    bool set_frame_data(const FrameData&) override;
    bool build_world(const Prepared& p, std::span<const DrawData> draws, uint64_t tick) override {
        gpu_.world = VK_NULL_HANDLE;
        if (rays_ && rays_->build(p, draws, tick)) gpu_.world = rays_->world();
        return gpu_.world != VK_NULL_HANDLE;
    }

    void compute(const char* name, Shader s, std::initializer_list<Source> sampled, std::initializer_list<Source> storage, uint32_t w, uint32_t h, std::span<const std::byte> push) override { gpu_.compute(name, s, sampled, storage, w, h, push); }
    void trace(const char* name, Shader query, Shader raygen, std::initializer_list<Source> sampled, std::initializer_list<Source> storage, uint32_t w, uint32_t h, std::span<const std::byte> push) override { gpu_.trace(name, query, raygen, sampled, storage, w, h, push); }
    void begin_rendering(std::initializer_list<ColorTarget> colors, const DepthTarget& depth, uint32_t w, uint32_t h) override { gpu_.begin_rendering(colors, depth, w, h); }
    void end_rendering() override { gpu_.end_rendering(); }
    void prepare(std::initializer_list<Source> images) override { for (const Source& s : images) if (Image* i = native(s.image)) gpu_.sample(*i); }
    void bind_images(std::initializer_list<Source> images) override { gpu_.bind_images(VK_PIPELINE_BIND_POINT_GRAPHICS, images); }
    bool bind(const PipelineKey& k) override { return gpu_.bind(k); }
    void warm_up(std::span<const PipelineKey> keys, std::span<const Shader> compute) override {
        for (const PipelineKey& k : keys) gpu_.ready(k);
        for (const Shader s : compute) gpu_.ready(s);
    }
    uint32_t pipelines_made() const override { return uint32_t(gpu_.pipelines_made()); }
    uint32_t structures_built() const override { return rays_ ? rays_->built() : 0; }
    void push(std::span<const std::byte> p) override { gpu_.push(p); }
    void picture(uint32_t, int) override {}     // shaders index the table themselves
    void viewport(float x, float y, float w, float h) override { gpu_.viewport(x, y, w, h); }
    void cull(bool back) override { vkCmdSetCullMode(gpu_.cmd(), back ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE); }
    void depth_state(bool test, bool write, uint8_t function, bool reversed) override {
        vkCmdSetDepthTestEnable(gpu_.cmd(), test);
        vkCmdSetDepthWriteEnable(gpu_.cmd(), write);
        vkCmdSetDepthCompareOp(gpu_.cmd(), compare(function, reversed));
    }
    void depth_bias(float slope) override { vkCmdSetDepthBias(gpu_.cmd(), 0, 0, slope); }
    void clear(const float* color, const float* depth, uint32_t w, uint32_t h) override {
        VkClearAttachment a[2]{};
        uint32_t n = 0;
        if (color) { a[n].aspectMask = VK_IMAGE_ASPECT_COLOR_BIT; std::copy_n(color, 4, a[n++].clearValue.color.float32); }
        if (depth) { a[n].aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT; a[n++].clearValue.depthStencil = {*depth, 0}; }
        const VkClearRect r{{{0, 0}, {w, h}}, 0, 1};
        if (n) vkCmdClearAttachments(gpu_.cmd(), n, a, 1, &r);
    }
    void draw_indexed(Indices from, uint32_t count, uint32_t first, uint32_t base_vertex, uint32_t instance) override {
        const Bound wanted = from == Indices::Meshes ? kMeshes : kTransformed;
        if (bound_ != wanted) {
            if (from == Indices::Meshes) vkCmdBindIndexBuffer(gpu_.cmd(), indices_.buffer, 0, VK_INDEX_TYPE_UINT32);
            else vkCmdBindIndexBuffer(gpu_.cmd(), tl_indices_.buffer, tl_indices_.offset, VK_INDEX_TYPE_UINT16);
            bound_ = wanted;
        }
        vkCmdDrawIndexed(gpu_.cmd(), count, 1, first, int32_t(base_vertex), instance);
    }
    void draw(uint32_t vertices, uint32_t instances, uint32_t first_vertex, uint32_t first_instance) override { vkCmdDraw(gpu_.cmd(), vertices, instances, first_vertex, first_instance); }
    void timestamp(const char* name) override { gpu_.timestamp(name); }

    const std::vector<PassTime>& passes() const override { return gpu_.times.passes(); }
    float gpu_ms() const override { return gpu_.times.total(); }
    uint64_t memory_in_use() const override { return gpu_.memory_in_use(); }

private:
    enum Bound : uint8_t { kNone, kMeshes, kTransformed };
    bool adopt(render::Image& i, const NewImage& w, Format format) {
        Image made;
        if (!gpu_.make_image(made, w)) return false;
        i = {new Image(made), w.width, w.height, w.levels, uint32_t(w.samples), format};
        return true;
    }
    Gpu gpu_;
    std::unique_ptr<Swapchain> swapchain_;
    Buffer vertices_, indices_, copy_;
    std::unique_ptr<RayTracing> rays_;
    render::Image window_;
    std::array<render::Image*, kPictures> pictures_{};
    uint64_t version_ = 0, written_[kSlots]{};
    Slice tl_indices_;
    Bound bound_ = kNone;
};

bool VulkanDevice::upload_picture(render::Image& out, const uint32_t* rgba, uint32_t w, uint32_t h, bool mips) {
    const uint32_t levels = mips ? uint32_t(std::bit_width(std::max(w, h))) : 1;
    Image made;
    // Stored as sRGB so that blits filter in linear light; the plain view is for the original's display-value arithmetic.
    if (!gpu_.make_image(made, {w, h, VK_FORMAT_R8G8B8A8_SRGB, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, levels, VK_SAMPLE_COUNT_1_BIT, false, true})) return false;
    const VkDeviceSize bytes = VkDeviceSize(w) * h * 4;
    const Slice s = gpu_.stream(bytes);
    if (!s.data) { gpu_.retire(made); return false; }
    std::memcpy(s.data, rgba, bytes);
    gpu_.use(made, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, true);
    gpu_.flush();
    const VkBufferImageCopy region{s.offset, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {w, h, 1}};
    vkCmdCopyBufferToImage(gpu_.cmd(), s.buffer, made.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
    for (uint32_t i = 0; i < levels; ++i) {     // each level becomes the source of the next
        if (i) {
            VkImageBlit b{};
            b.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i - 1, 0, 1};
            b.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i, 0, 1};
            b.srcOffsets[1] = {int32_t(std::max(w >> (i - 1), 1u)), int32_t(std::max(h >> (i - 1), 1u)), 1};
            b.dstOffsets[1] = {int32_t(std::max(w >> i, 1u)), int32_t(std::max(h >> i, 1u)), 1};
            vkCmdBlitImage(gpu_.cmd(), made.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, made.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b, VK_FILTER_LINEAR);
        }
        VkImageMemoryBarrier2 b{.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        b.srcStageMask = b.dstStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
        b.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        b.dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;
        b.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        b.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = made.image;
        b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, i, 1, 0, 1};
        VkDependencyInfo d{.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        d.imageMemoryBarrierCount = 1;
        d.pImageMemoryBarriers = &b;
        vkCmdPipelineBarrier2(gpu_.cmd(), &d);
    }
    made.layout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    made.stages = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
    made.access = VK_ACCESS_2_TRANSFER_READ_BIT;
    made.written = false;
    gpu_.sample(made);
    release(out);
    out = {new Image(made), w, h, levels, 1, Format::Rgba8};
    return true;
}

bool VulkanDevice::set_frame_data(const FrameData& d) {
    const auto stream = [&](std::span<const std::byte> a, std::span<const std::byte> b = {}, VkDeviceSize alignment = 16) {
        const Slice s = gpu_.stream(a.size() + b.size(), alignment);
        if (s.data && !a.empty()) std::memcpy(s.data, a.data(), a.size());
        if (s.data && !b.empty()) std::memcpy(s.data + a.size(), b.data(), b.size());
        return s;
    };
    const Slice globals = stream(d.globals, {}, gpu_.properties.limits.minUniformBufferOffsetAlignment);
    const Slice storage[] = {stream(d.draws), stream(d.cameras), stream(d.particles), stream(d.tl_vertices, d.tl_vertices_more), stream(d.sprites)};
    tl_indices_ = stream(d.tl_indices);
    if (!globals.data || !tl_indices_.data || std::ranges::any_of(storage, [](const Slice& s) { return !s.data; })) return false;
    const VkDescriptorBufferInfo infos[] = {{globals.buffer, globals.offset, d.globals.size()}, {vertices_.buffer, 0, VK_WHOLE_SIZE}, {indices_.buffer, 0, VK_WHOLE_SIZE}, {storage[0].buffer, storage[0].offset, storage[0].size},
                                            {storage[1].buffer, storage[1].offset, storage[1].size}, {storage[2].buffer, storage[2].offset, storage[2].size}, {storage[3].buffer, storage[3].offset, storage[3].size}, {storage[4].buffer, storage[4].offset, storage[4].size}};
    constexpr uint32_t kBindings[] = {0, 1, 2, 3, 4, 5, 8, 11};
    VkWriteDescriptorSet writes[9];
    for (uint32_t i = 0; i < 8; ++i)
        writes[i] = {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .pNext = nullptr, .dstSet = gpu_.frame_set(), .dstBinding = kBindings[i], .dstArrayElement = 0, .descriptorCount = 1,
                     .descriptorType = i ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .pImageInfo = nullptr, .pBufferInfo = &infos[i], .pTexelBufferView = nullptr};
    uint32_t count = 8;
    VkDescriptorImageInfo images[kTextureViews];
    if (uint64_t& written = written_[gpu_.slot()]; written != version_) {
        written = version_;
        for (uint32_t i = 0; i < kTextureViews; ++i) {
            const Image& image = *native(pictures_[i / 2]);
            images[i] = {VK_NULL_HANDLE, i & 1 ? image.view : image.plain, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        }
        writes[count++] = {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .pNext = nullptr, .dstSet = gpu_.frame_set(), .dstBinding = 7, .dstArrayElement = 0, .descriptorCount = kTextureViews,
                           .descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, .pImageInfo = images, .pBufferInfo = nullptr, .pTexelBufferView = nullptr};
    }
    vkUpdateDescriptorSets(gpu_.device, count, writes, 0, nullptr);
    gpu_.flush();
    return true;
}
} // namespace
} // namespace axy::render::vulkan

namespace axy::render {
std::unique_ptr<Device> make_vulkan_device(const BackendRequest& r, std::string& error) {
    auto d = std::make_unique<vulkan::VulkanDevice>();
    if (!d->init(r, error)) return nullptr;
    return d;
}
} // namespace axy::render
