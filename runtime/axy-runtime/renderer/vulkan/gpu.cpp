#include "vulkan/gpu.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <algorithm>
#include <cstring>
#include <format>
#include <fstream>
#include "core/log.h"
#include "renderer/texture_cache.h"

namespace axy::render::vulkan {
namespace {
using log::Cat;
constexpr VkDeviceSize kChunk = 8u << 20;
constexpr uint32_t kQueries = 128, kSetsPerPool = 96;
constexpr VkAccessFlags2 kWrites = VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT |
    VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR;

VkBlendFactor blend_factor(uint8_t d3d) {
    switch (d3d) {
    case 1: return VK_BLEND_FACTOR_ZERO;
    case 3: return VK_BLEND_FACTOR_SRC_COLOR;
    case 4: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case 5: return VK_BLEND_FACTOR_SRC_ALPHA;
    case 6: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case 9: return VK_BLEND_FACTOR_DST_COLOR;
    case 10: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    default: return VK_BLEND_FACTOR_ONE;
    }
}
std::filesystem::path cache_file() { return cache_config().directory / "pipelines.vkcache"; }
} // namespace

VkFormat vulkan_format(Format f) {
    switch (f) {
    case Format::Rgba8: return VK_FORMAT_R8G8B8A8_UNORM;
    case Format::Rgb10A2: return VK_FORMAT_A2B10G10R10_UNORM_PACK32;
    case Format::Rgba16f: return VK_FORMAT_R16G16B16A16_SFLOAT;
    case Format::R11G11B10f: return VK_FORMAT_B10G11R11_UFLOAT_PACK32;
    case Format::Rg16f: return VK_FORMAT_R16G16_SFLOAT;
    case Format::Rg32f: return VK_FORMAT_R32G32_SFLOAT;
    case Format::R32f: return VK_FORMAT_R32_SFLOAT;
    case Format::R16f: return VK_FORMAT_R16_SFLOAT;
    case Format::Rg8: return VK_FORMAT_R8G8_UNORM;
    case Format::R8: return VK_FORMAT_R8_UNORM;
    case Format::Depth32f: return VK_FORMAT_D32_SFLOAT;
    case Format::None: case Format::Window: break;
    }
    return VK_FORMAT_UNDEFINED;
}

bool Gpu::check(VkResult r, const char* what) {
    if (r >= 0) return true;
    log::error(Cat::Renderer, "{} failed: {} ({})", what, result_name(r), int(r));
    if (r == VK_ERROR_DEVICE_LOST) lost_ = true;
    return false;
}

// ------------------------------------------------------------------------------------------------ setup

bool Gpu::pick(std::string& error) {
    uint32_t count = 0;
    vkEnumeratePhysicalDevices(vk_instance, &count, nullptr);
    std::vector<VkPhysicalDevice> all(count);
    vkEnumeratePhysicalDevices(vk_instance, &count, all.data());
    int best = -1;
    std::string refused;
    for (VkPhysicalDevice d : all) {
        VkPhysicalDeviceDriverProperties driver{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
        VkPhysicalDeviceProperties2 p{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &driver};
        vkGetPhysicalDeviceProperties2(d, &p);
        const auto refuse = [&](const char* why) { refused += std::format("{}{}: {}", refused.empty() ? "" : ", ", p.properties.deviceName, why); };
        if (p.properties.apiVersion < VK_API_VERSION_1_3) { refuse("older than Vulkan 1.3"); continue; }
        uint32_t n = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(d, &n, nullptr);
        std::vector<VkQueueFamilyProperties> families(n);
        vkGetPhysicalDeviceQueueFamilyProperties(d, &n, families.data());
        uint32_t f = 0;
        for (; f < n; ++f) {
            VkBool32 shows = surface == VK_NULL_HANDLE;
            if (surface) vkGetPhysicalDeviceSurfaceSupportKHR(d, f, surface, &shows);
            if (shows && (families[f].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) == (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) break;
        }
        if (f == n) { refuse(surface ? "cannot show pictures in this window" : "no graphics queue"); continue; }
        const int score = p.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3 : p.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2
                          : p.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU ? 0 : 1;
        if (score <= best) continue;
        best = score;
        physical = d;
        properties = p.properties;
        family = f;
        timestamp_bits_ = families[f].timestampValidBits;
        device_name = p.properties.deviceName;
        driver_name = std::format("{} {}", driver.driverName, driver.driverInfo);
    }
    if (best < 0) error = refused.empty() ? "no Vulkan device" : refused;
    return best >= 0;
}

bool Gpu::create_device(std::string& error) {
    uint32_t count = 0;
    vkEnumerateDeviceExtensionProperties(physical, nullptr, &count, nullptr);
    std::vector<VkExtensionProperties> available(count);
    vkEnumerateDeviceExtensionProperties(physical, nullptr, &count, available.data());
    const auto has = [&](const char* name) { return std::ranges::any_of(available, [name](const auto& e) { return !std::strcmp(e.extensionName, name); }); };

    VkPhysicalDeviceRayQueryFeaturesKHR rq{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR};
    VkPhysicalDeviceAccelerationStructureFeaturesKHR as{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR, .pNext = &rq};
    VkPhysicalDeviceVulkan13Features f13{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    VkPhysicalDeviceVulkan12Features f12{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .pNext = &f13};
    VkPhysicalDeviceFeatures2 have{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &f12};
    const bool rt_extensions = has(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME) && has(VK_KHR_RAY_QUERY_EXTENSION_NAME) && has(VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME);
    const bool pipeline_extensions = has(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME) && has(VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME) && has(VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME);
    VkPhysicalDeviceRayTracingPipelineFeaturesKHR rp{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_FEATURES_KHR};
    if (rt_extensions) f13.pNext = &as;
    else if (pipeline_extensions) { f13.pNext = &as; as.pNext = &rp; }
    VkPhysicalDevicePresentIdFeaturesKHR present_id{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR};
    VkPhysicalDevicePresentWaitFeaturesKHR present{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR, .pNext = &present_id};
    if (surface && has(VK_KHR_PRESENT_ID_EXTENSION_NAME) && has(VK_KHR_PRESENT_WAIT_EXTENSION_NAME)) { present_id.pNext = have.pNext; have.pNext = &present; }
    vkGetPhysicalDeviceFeatures2(physical, &have);
    present_wait = present.presentWait && present_id.presentId && vkWaitForPresentKHR;
    ray_query = rt_extensions && rq.rayQuery && as.accelerationStructure && f12.bufferDeviceAddress && vkCmdBuildAccelerationStructuresKHR;
    ray_pipeline = !ray_query && pipeline_extensions && rp.rayTracingPipeline && as.accelerationStructure && f12.bufferDeviceAddress && vkCmdTraceRaysKHR;
    if (ray_pipeline) ray_stage = VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR;
    const char* missing = !f13.dynamicRendering ? "dynamic rendering" : !f13.synchronization2 ? "synchronization2" : !f12.shaderSampledImageArrayNonUniformIndexing ? "descriptor indexing"
        : !f12.scalarBlockLayout ? "scalar block layout" : !have.features.shaderStorageImageWriteWithoutFormat ? "storage images without format" : !have.features.shaderStorageImageExtendedFormats ? "extended storage formats" : nullptr;
    if (missing) { error = std::format("{} has no {}", device_name, missing); return false; }

    std::vector<const char*> extensions;
    if (surface) {
        extensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
        if (has(VK_EXT_HDR_METADATA_EXTENSION_NAME)) extensions.push_back(VK_EXT_HDR_METADATA_EXTENSION_NAME);
        if (present_wait) extensions.insert(extensions.end(), {VK_KHR_PRESENT_ID_EXTENSION_NAME, VK_KHR_PRESENT_WAIT_EXTENSION_NAME});
    }
    VkPhysicalDeviceRayQueryFeaturesKHR use_rq{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR, .rayQuery = VK_TRUE};
    VkPhysicalDeviceAccelerationStructureFeaturesKHR use_as{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR, .pNext = &use_rq};
    use_as.accelerationStructure = VK_TRUE;
    VkPhysicalDeviceVulkan13Features use13{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    use13.dynamicRendering = use13.synchronization2 = VK_TRUE;
    use13.maintenance4 = f13.maintenance4;
    use13.shaderDemoteToHelperInvocation = VK_TRUE; // every 1.3 device has it
    VkPhysicalDeviceVulkan12Features use12{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .pNext = &use13};
    use12.scalarBlockLayout = use12.shaderSampledImageArrayNonUniformIndexing = VK_TRUE;
    use12.bufferDeviceAddress = f12.bufferDeviceAddress;
    use12.descriptorBindingPartiallyBound = f12.descriptorBindingPartiallyBound;
    VkPhysicalDeviceFeatures2 features{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &use12};
    features.features.samplerAnisotropy = have.features.samplerAnisotropy;
    features.features.fillModeNonSolid = lines = have.features.fillModeNonSolid;
    features.features.shaderSampledImageArrayDynamicIndexing = have.features.shaderSampledImageArrayDynamicIndexing;
    features.features.shaderStorageImageWriteWithoutFormat = features.features.shaderStorageImageExtendedFormats = VK_TRUE;
    if (!f12.descriptorBindingPartiallyBound) { error = std::format("{} has no partially bound descriptors", device_name); return false; }
    VkPhysicalDeviceRayTracingPipelineFeaturesKHR use_rp{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_FEATURES_KHR, .pNext = nullptr, .rayTracingPipeline = VK_TRUE};
    if (can_trace()) {
        extensions.insert(extensions.end(), {VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME, ray_query ? VK_KHR_RAY_QUERY_EXTENSION_NAME : VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME, VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME});
        use13.pNext = &use_as;
        if (ray_pipeline) use_as.pNext = &use_rp;
        VkPhysicalDeviceAccelerationStructurePropertiesKHR limits{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR};
        VkPhysicalDeviceProperties2 p{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &limits};
        vkGetPhysicalDeviceProperties2(physical, &p);
        scratch_alignment = std::max(limits.minAccelerationStructureScratchOffsetAlignment, 16u);
        if (ray_pipeline) {
            VkPhysicalDeviceRayTracingPipelinePropertiesKHR groups{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_PROPERTIES_KHR};
            p.pNext = &groups;
            vkGetPhysicalDeviceProperties2(physical, &p);
            handle_size_ = groups.shaderGroupHandleSize;
            const uint32_t a = std::max(groups.shaderGroupBaseAlignment, groups.shaderGroupHandleAlignment);
            handle_stride_ = (handle_size_ + a - 1) / a * a;
        }
    }
    VkPhysicalDevicePresentIdFeaturesKHR use_id{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR, .pNext = nullptr, .presentId = VK_TRUE};
    VkPhysicalDevicePresentWaitFeaturesKHR use_wait{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR, .pNext = &use_id, .presentWait = VK_TRUE};
    if (present_wait) { use_id.pNext = features.pNext; features.pNext = &use_wait; }
    const float priority = 1;
    VkDeviceQueueCreateInfo q{.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    q.queueFamilyIndex = family;
    q.queueCount = 1;
    q.pQueuePriorities = &priority;
    VkDeviceCreateInfo info{.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &features};
    info.queueCreateInfoCount = 1;
    info.pQueueCreateInfos = &q;
    info.enabledExtensionCount = uint32_t(extensions.size());
    info.ppEnabledExtensionNames = extensions.data();
    if (const VkResult r = vkCreateDevice(physical, &info, nullptr, &device); r != VK_SUCCESS) {
        device = VK_NULL_HANDLE;
        error = std::format("vkCreateDevice failed: {} ({})", result_name(r), int(r));
        return false;
    }
    vkGetDeviceQueue(device, family, 0, &queue);
    VmaVulkanFunctions functions{};
    functions.vkGetInstanceProcAddr = vkGetInstanceProcAddr;
    functions.vkGetDeviceProcAddr = vkGetDeviceProcAddr;
    VmaAllocatorCreateInfo a{};
    a.flags = use12.bufferDeviceAddress ? VmaAllocatorCreateFlags(VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT) : 0;
    a.physicalDevice = physical;
    a.device = device;
    a.instance = vk_instance;
    a.vulkanApiVersion = VK_API_VERSION_1_3;
    a.pVulkanFunctions = &functions;
    if (vmaCreateAllocator(&a, &allocator) != VK_SUCCESS) { error = "no Vulkan memory allocator"; return false; }
    const auto& l = properties.limits;
    sample_counts = l.framebufferColorSampleCounts & l.framebufferDepthSampleCounts;
    return true;
}

void Gpu::load_cache() {
    std::vector<char> data;
    if (std::ifstream f(cache_file(), std::ios::binary); f) data.assign(std::istreambuf_iterator<char>(f), {});
    // The driver ignores data of another device or version, but a cut file is refused here.
    VkPipelineCacheHeaderVersionOne h{};
    if (data.size() >= sizeof h) std::memcpy(&h, data.data(), sizeof h);
    if (h.vendorID != properties.vendorID || h.deviceID != properties.deviceID || std::memcmp(h.pipelineCacheUUID, properties.pipelineCacheUUID, VK_UUID_SIZE)) data.clear();
    VkPipelineCacheCreateInfo info{.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    info.initialDataSize = data.size();
    info.pInitialData = data.data();
    if (vkCreatePipelineCache(device, &info, nullptr, &cache_) != VK_SUCCESS) cache_ = VK_NULL_HANDLE;
}
void Gpu::save_cache() {
    if (!cache_ || made_pipelines_ == cached_pipelines_ || lost_) return;
    size_t size = 0;
    vkGetPipelineCacheData(device, cache_, &size, nullptr);
    std::vector<char> data(size);
    if (!size || vkGetPipelineCacheData(device, cache_, &size, data.data()) != VK_SUCCESS) return;
    std::error_code ec;
    const auto file = cache_file();
    std::filesystem::create_directories(file.parent_path(), ec);
    auto part = file;
    part += ".part";
    std::ofstream f(part, std::ios::binary);
    f.write(data.data(), std::streamsize(size));
    f.close();
    if (f.fail()) std::filesystem::remove(part, ec);
    else std::filesystem::rename(part, file, ec);
    cached_pipelines_ = made_pipelines_;
}

bool Gpu::create_objects(std::string& error) {
    error = "Vulkan objects could not be created";
    load_cache();
    // Order as in shaders/common.glsl.
    const auto sampler = [&](size_t i, VkFilter filter, VkSamplerMipmapMode mip, VkSamplerAddressMode address, float lod, float anisotropy, bool compare) {
        VkSamplerCreateInfo s{.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        s.magFilter = s.minFilter = filter;
        s.mipmapMode = mip;
        s.addressModeU = s.addressModeV = s.addressModeW = address;
        s.maxLod = lod;
        s.anisotropyEnable = anisotropy > 1;
        s.maxAnisotropy = anisotropy;
        s.compareEnable = compare;
        s.compareOp = VK_COMPARE_OP_GREATER_OR_EQUAL;
        s.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK;
        return check(vkCreateSampler(device, &s, nullptr, &samplers_[i]), "vkCreateSampler");
    };
    VkPhysicalDeviceFeatures2 have{.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    vkGetPhysicalDeviceFeatures2(physical, &have);
    const float aniso = have.features.samplerAnisotropy ? std::min(properties.limits.maxSamplerAnisotropy, 16.f) : 1;
    constexpr auto kRepeat = VK_SAMPLER_ADDRESS_MODE_REPEAT, kClamp = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    constexpr auto kNear = VK_SAMPLER_MIPMAP_MODE_NEAREST, kSmooth = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    if (!sampler(0, VK_FILTER_LINEAR, kNear, kRepeat, 0, 1, false) || !sampler(1, VK_FILTER_NEAREST, kNear, kRepeat, 0, 1, false) ||
        !sampler(2, VK_FILTER_LINEAR, kSmooth, kRepeat, VK_LOD_CLAMP_NONE, aniso, false) || !sampler(3, VK_FILTER_LINEAR, kSmooth, kClamp, VK_LOD_CLAMP_NONE, 1, false) ||
        !sampler(4, VK_FILTER_NEAREST, kNear, kClamp, VK_LOD_CLAMP_NONE, 1, false) || !sampler(5, VK_FILTER_LINEAR, kSmooth, kRepeat, VK_LOD_CLAMP_NONE, 1, false) ||
        !sampler(6, VK_FILTER_LINEAR, kNear, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER, 0, 1, true)) return false;

    constexpr VkShaderStageFlags kAll = VK_SHADER_STAGE_ALL;
    std::vector<VkDescriptorSetLayoutBinding> frame{
        {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, kAll, nullptr}, {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, kAll, nullptr}, {2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, kAll, nullptr},
        {3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, kAll, nullptr}, {4, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, kAll, nullptr}, {5, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, kAll, nullptr},
        {6, VK_DESCRIPTOR_TYPE_SAMPLER, 6, kAll, samplers_.data()}, {7, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, kTextureViews, kAll, nullptr},
        {8, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, kAll, nullptr}, {9, VK_DESCRIPTOR_TYPE_SAMPLER, 1, kAll, &samplers_[6]}, {11, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, kAll, nullptr}};
    std::vector<VkDescriptorSetLayoutBinding> pass;
    for (uint32_t i = 0; i < kSampledImages; ++i) pass.push_back({i, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, kAll, nullptr});
    for (uint32_t i = 0; i < kStorageImages; ++i) pass.push_back({kSampledImages + i, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, kAll, nullptr});
    if (can_trace()) pass.push_back({kSampledImages + kStorageImages, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1, kAll, nullptr});
    const std::vector<VkDescriptorBindingFlags> partial(std::max(frame.size(), pass.size()), VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT);
    const auto set_layout = [&](const auto& bindings, VkDescriptorSetLayout& out) {
        VkDescriptorSetLayoutBindingFlagsCreateInfo flags{.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO};
        flags.bindingCount = uint32_t(bindings.size());
        flags.pBindingFlags = partial.data();
        VkDescriptorSetLayoutCreateInfo info{.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .pNext = &flags};
        info.bindingCount = uint32_t(bindings.size());
        info.pBindings = bindings.data();
        return check(vkCreateDescriptorSetLayout(device, &info, nullptr, &out), "vkCreateDescriptorSetLayout");
    };
    if (!set_layout(frame, frame_layout_) || !set_layout(pass, pass_layout_)) return false;
    const VkPushConstantRange push{VK_SHADER_STAGE_ALL, 0, 128};
    const VkDescriptorSetLayout sets[] = {frame_layout_, pass_layout_};
    VkPipelineLayoutCreateInfo layout{.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layout.setLayoutCount = 2;
    layout.pSetLayouts = sets;
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &push;
    if (!check(vkCreatePipelineLayout(device, &layout, nullptr, &layout_), "vkCreatePipelineLayout")) return false;

    std::vector<VkDescriptorPoolSize> sizes{{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, kSlots}, {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 7 * kSlots}, {VK_DESCRIPTOR_TYPE_SAMPLER, 7 * kSlots},
                                            {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, kTextureViews * kSlots}};
    VkDescriptorPoolCreateInfo pool{.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pool.maxSets = kSlots;
    pool.poolSizeCount = uint32_t(sizes.size());
    pool.pPoolSizes = sizes.data();
    if (!check(vkCreateDescriptorPool(device, &pool, nullptr, &frame_pool_), "vkCreateDescriptorPool")) return false;

    for (Slot& s : slots_) {
        VkCommandPoolCreateInfo commands{.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        commands.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        commands.queueFamilyIndex = family;
        if (!check(vkCreateCommandPool(device, &commands, nullptr, &s.pool), "vkCreateCommandPool")) return false;
        VkCommandBufferAllocateInfo buffer{.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        buffer.commandPool = s.pool;
        buffer.commandBufferCount = 1;
        if (!check(vkAllocateCommandBuffers(device, &buffer, &s.cmd), "vkAllocateCommandBuffers")) return false;
        const VkFenceCreateInfo fence{.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        if (!check(vkCreateFence(device, &fence, nullptr, &s.done), "vkCreateFence")) return false;
        if (timestamp_bits_) {
            VkQueryPoolCreateInfo q{.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            q.queryType = VK_QUERY_TYPE_TIMESTAMP;
            q.queryCount = kQueries;
            if (!check(vkCreateQueryPool(device, &q, nullptr, &s.queries), "vkCreateQueryPool")) return false;
        }
        VkDescriptorSetAllocateInfo set{.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        set.descriptorPool = frame_pool_;
        set.descriptorSetCount = 1;
        set.pSetLayouts = &frame_layout_;
        if (!check(vkAllocateDescriptorSets(device, &set, &s.set), "vkAllocateDescriptorSets")) return false;
    }
    error.clear();
    return true;
}

bool Gpu::init(SDL_Window* window, std::string& error) {
    vk_instance = instance(window != nullptr, error);
    if (!vk_instance) return false;
    if (window && !SDL_Vulkan_CreateSurface(window, vk_instance, nullptr, &surface)) { error = SDL_GetError(); return false; }
    return pick(error) && create_device(error) && create_objects(error);
}

Gpu::~Gpu() {
    if (device) {
        vkDeviceWaitIdle(device);
        save_cache();
        for (Slot& s : slots_) {
            recycle(s);
            for (Buffer& b : s.chunks) destroy(b);
            for (VkDescriptorPool p : s.pools) vkDestroyDescriptorPool(device, p, nullptr);
            vkDestroyQueryPool(device, s.queries, nullptr);
            vkDestroyFence(device, s.done, nullptr);
            vkDestroyCommandPool(device, s.pool, nullptr);
        }
        for (const Made& p : pipelines_) vkDestroyPipeline(device, p.pipeline, nullptr);
        for (Pipeline& p : compute_) { vkDestroyPipeline(device, p.pipeline, nullptr); destroy(p.table); }
        for (VkShaderModule m : modules_) vkDestroyShaderModule(device, m, nullptr);
        vkDestroyPipelineCache(device, cache_, nullptr);
        vkDestroyDescriptorPool(device, frame_pool_, nullptr);
        vkDestroyPipelineLayout(device, layout_, nullptr);
        vkDestroyDescriptorSetLayout(device, frame_layout_, nullptr);
        vkDestroyDescriptorSetLayout(device, pass_layout_, nullptr);
        for (VkSampler s : samplers_) vkDestroySampler(device, s, nullptr);
        if (allocator) vmaDestroyAllocator(allocator);
        vkDestroyDevice(device, nullptr);
    }
    if (surface) SDL_Vulkan_DestroySurface(vk_instance, surface, nullptr);
}

// ------------------------------------------------------------------------------------------------ memory

bool Gpu::make_image(Image& out, const NewImage& w) {
    out = {};
    out.format = w.format; out.width = std::max(w.width, 1u); out.height = std::max(w.height, 1u); out.levels = w.levels; out.samples = w.samples;
    out.aspect = w.format == VK_FORMAT_D32_SFLOAT ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    VkImageCreateInfo info{.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    info.flags = w.plain_view ? VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT : 0;
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = w.format;
    info.extent = {out.width, out.height, 1};
    info.mipLevels = w.levels;
    info.arrayLayers = 1;
    info.samples = w.samples;
    info.usage = w.usage;
    VmaAllocationCreateInfo memory{};
    memory.usage = VMA_MEMORY_USAGE_AUTO;
    if (w.usage & (VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_STORAGE_BIT)) memory.flags = VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;
    VmaAllocationInfo got{};
    if (!check(vmaCreateImage(allocator, &info, &memory, &out.image, &out.memory, &got), "vmaCreateImage")) { out = {}; return false; }
    out.bytes = got.size;
    const auto view = [&](VkImageView& v, VkFormat format, uint32_t level, uint32_t count, VkImageUsageFlags usage) {
        VkImageViewUsageCreateInfo restrict_usage{.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO, .pNext = nullptr, .usage = usage};
        VkImageViewCreateInfo i{.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .pNext = &restrict_usage};
        i.image = out.image;
        i.viewType = VK_IMAGE_VIEW_TYPE_2D;
        i.format = format;
        i.subresourceRange = {out.aspect, level, count, 0, 1};
        return check(vkCreateImageView(device, &i, nullptr, &v), "vkCreateImageView");
    };
    bool ok = view(out.view, w.format, 0, w.levels, w.usage);
    if (w.plain_view) ok = ok && view(out.plain, VK_FORMAT_R8G8B8A8_UNORM, 0, w.levels, VK_IMAGE_USAGE_SAMPLED_BIT);
    if (w.level_views) for (uint32_t i = 0; i < w.levels && ok; ++i) ok = view(out.level[i], w.format, i, 1, w.usage);
    if (!ok) destroy(out);
    return ok;
}
bool Gpu::make_buffer(Buffer& out, VkDeviceSize size, VkBufferUsageFlags usage, bool host, VkDeviceSize alignment) {
    out = {};
    VkBufferCreateInfo info{.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size = size;
    info.usage = usage;
    VmaAllocationCreateInfo memory{};
    memory.usage = VMA_MEMORY_USAGE_AUTO;
    if (host) memory.flags = VMA_ALLOCATION_CREATE_MAPPED_BIT | (usage == VK_BUFFER_USAGE_TRANSFER_DST_BIT ? VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT : VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT);
    VmaAllocationInfo got{};
    if (!check(vmaCreateBufferWithAlignment(allocator, &info, &memory, std::max<VkDeviceSize>(alignment, 16), &out.buffer, &out.memory, &got), "vmaCreateBuffer")) { out = {}; return false; }
    out.size = size;
    out.data = static_cast<std::byte*>(got.pMappedData);
    if (usage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT) {
        const VkBufferDeviceAddressInfo a{.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, .pNext = nullptr, .buffer = out.buffer};
        out.address = vkGetBufferDeviceAddress(device, &a);
    }
    return true;
}
void Gpu::destroy(Image& i) {
    if (i.memory) {
        vkDestroyImageView(device, i.view, nullptr);
        vkDestroyImageView(device, i.plain, nullptr);
        for (VkImageView v : i.level) vkDestroyImageView(device, v, nullptr);
        vmaDestroyImage(allocator, i.image, i.memory);
    }
    i = {};
}
void Gpu::destroy(Buffer& b) { if (b.buffer) vmaDestroyBuffer(allocator, b.buffer, b.memory); b = {}; }
void Gpu::retire(Image& i) { if (i.image) now().images.push_back(i); i = {}; }
void Gpu::retire(Buffer& b) { if (b.buffer) now().buffers.push_back(b); b = {}; }
void Gpu::retire(VkAccelerationStructureKHR& a) { if (a) now().structures.push_back(a); a = VK_NULL_HANDLE; }

Slice Gpu::stream(VkDeviceSize bytes, VkDeviceSize alignment) {
    Slot& s = now();
    alignment = std::max(alignment, properties.limits.minStorageBufferOffsetAlignment);
    bytes = std::max<VkDeviceSize>(bytes, 16);
    for (;; ++s.chunk, s.used = 0) {
        if (s.chunk == s.chunks.size()) {
            Buffer b;
            VkBufferUsageFlags usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
            if (can_trace()) usage |= VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR;
            if (!make_buffer(b, std::max(kChunk, bytes), usage, true)) return {};
            s.chunks.push_back(b);
        }
        Buffer& b = s.chunks[s.chunk];
        const VkDeviceSize at = (s.used + alignment - 1) / alignment * alignment;
        if (at + bytes > b.size) continue;
        s.used = at + bytes;
        return {b.buffer, at, bytes, b.data + at, b.address + at};
    }
}
uint64_t Gpu::memory_in_use() const {
    VmaBudget budgets[VK_MAX_MEMORY_HEAPS]{};
    vmaGetHeapBudgets(allocator, budgets);
    const VkPhysicalDeviceMemoryProperties* p = nullptr;
    vmaGetMemoryProperties(allocator, &p);
    uint64_t sum = 0;
    for (uint32_t i = 0; i < p->memoryHeapCount; ++i) if (p->memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) sum += budgets[i].statistics.blockBytes;
    return sum;
}

// ------------------------------------------------------------------------------------------------ frames

void Gpu::collect_times(Slot& s) {              // of a slot whose work is done
    if (!s.submitted || !s.queries || s.names.size() < 2) return;
    uint64_t t[kQueries]{};
    const uint32_t n = uint32_t(s.names.size());
    const uint64_t mask = timestamp_bits_ >= 64 ? ~0ull : (1ull << timestamp_bits_) - 1;
    if (vkGetQueryPoolResults(device, s.queries, 0, n, sizeof t, t, 8, VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) times.collect(s.names, {t, n}, mask, double(properties.limits.timestampPeriod) * 1e-6);
    s.names.clear();
}
void Gpu::recycle(Slot& s) {
    collect_times(s);
    s.submitted = false;
    s.names.clear();
    for (VkAccelerationStructureKHR a : s.structures) vkDestroyAccelerationStructureKHR(device, a, nullptr);
    for (Image& i : s.images) destroy(i);
    for (Buffer& b : s.buffers) destroy(b);
    s.structures.clear(); s.images.clear(); s.buffers.clear();
    for (size_t p = 0; p < s.pools.size() && p <= s.set_pool; ++p) vkResetDescriptorPool(device, s.pools[p], 0);
    s.set_pool = 0;
    s.left = s.pools.empty() ? 0 : kSetsPerPool;
    s.chunk = 0;
    s.used = 0;
}

bool Gpu::begin() {
    if (lost_) return false;
    const uint32_t next = (slot_ + 1) % kSlots;
    Slot& s = slots_[next];
    if (s.submitted) {
        VkResult r = VK_TIMEOUT;
        for (int second = 0; second < 10 && r == VK_TIMEOUT; ++second) r = vkWaitForFences(device, 1, &s.done, VK_TRUE, 1'000'000'000);
        if (r != VK_SUCCESS) {
            if (r == VK_TIMEOUT) log::error(Cat::Renderer, "the GPU did not finish a frame within 10 s");
            else check(r, "vkWaitForFences");
            lost_ = true;
            return false;
        }
    }
    slot_ = next;
    recycle(s);
    vkResetCommandPool(device, s.pool, 0);
    VkCommandBufferBeginInfo info{.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (!check(vkBeginCommandBuffer(s.cmd, &info), "vkBeginCommandBuffer")) return false;
    if (s.queries) vkCmdResetQueryPool(s.cmd, s.queries, 0, kQueries);
    timestamp("");
    return true;
}

bool Gpu::submit(VkSemaphore wait, VkSemaphore signal) {
    Slot& s = now();
    flush();
    if (!check(vkEndCommandBuffer(s.cmd), "vkEndCommandBuffer")) { lost_ = true; return false; }
    VkCommandBufferSubmitInfo cmd{.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
    cmd.commandBuffer = s.cmd;
    VkSemaphoreSubmitInfo in{.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO}, out = in;
    in.semaphore = wait;
    in.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    out.semaphore = signal;
    out.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    VkSubmitInfo2 info{.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    info.waitSemaphoreInfoCount = wait ? 1 : 0;
    info.pWaitSemaphoreInfos = &in;
    info.commandBufferInfoCount = 1;
    info.pCommandBufferInfos = &cmd;
    info.signalSemaphoreInfoCount = signal ? 1 : 0;
    info.pSignalSemaphoreInfos = &out;
    vkResetFences(device, 1, &s.done);
    s.submitted = check(vkQueueSubmit2(queue, 1, &info, s.done), "vkQueueSubmit2");
    if (!s.submitted) lost_ = true;             // the recorded state of images no longer matches the device
    return s.submitted;
}
bool Gpu::wait_idle_slot() {
    Slot& s = now();
    if (!s.submitted) return false;
    if (vkWaitForFences(device, 1, &s.done, VK_TRUE, 20'000'000'000) == VK_SUCCESS) { collect_times(s); return true; }
    lost_ = true;
    return false;
}
void Gpu::wait_idle() { if (device) check(vkDeviceWaitIdle(device), "vkDeviceWaitIdle"); }

void Gpu::timestamp(const char* name) {
    Slot& s = now();
    if (!s.queries || s.names.size() == kQueries) return;
    vkCmdWriteTimestamp2(s.cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, s.queries, uint32_t(s.names.size()));
    s.names.push_back(name);
}

// ------------------------------------------------------------------------------------------------ barriers and passes

void Gpu::use(Image& i, VkImageLayout layout, VkPipelineStageFlags2 stages, VkAccessFlags2 access, bool discard) {
    const bool writes = access & kWrites;
    if (!discard && layout == i.layout && !writes && !i.written && (i.stages & stages) == stages && (i.access & access) == access) return;
    if (!discard && layout == i.layout && !writes && i.written == false) { // another reader: chain behind the earlier ones
        VkImageMemoryBarrier2 b{.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        b.srcStageMask = i.stages; b.dstStageMask = stages; b.dstAccessMask = access; b.oldLayout = b.newLayout = layout;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        b.image = i.image; b.subresourceRange = {i.aspect, 0, VK_REMAINING_MIP_LEVELS, 0, 1};
        image_barriers_.push_back(b);
        i.stages |= stages; i.access |= access;
        return;
    }
    VkImageMemoryBarrier2 b{.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    b.srcStageMask = i.stages; b.srcAccessMask = i.access & kWrites;
    b.dstStageMask = stages; b.dstAccessMask = access;
    b.oldLayout = discard ? VK_IMAGE_LAYOUT_UNDEFINED : i.layout;
    b.newLayout = layout;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = i.image;
    b.subresourceRange = {i.aspect, 0, VK_REMAINING_MIP_LEVELS, 0, 1};
    image_barriers_.push_back(b);
    i.layout = layout; i.stages = stages; i.access = access; i.written = writes;
}
void Gpu::use(const Buffer&, VkPipelineStageFlags2 from, VkAccessFlags2 wrote, VkPipelineStageFlags2 to, VkAccessFlags2 reads) {
    VkMemoryBarrier2 b{.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    b.srcStageMask = from; b.srcAccessMask = wrote; b.dstStageMask = to; b.dstAccessMask = reads;
    memory_barriers_.push_back(b);
}
void Gpu::flush() {
    if (image_barriers_.empty() && memory_barriers_.empty()) return;
    VkDependencyInfo d{.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    d.memoryBarrierCount = uint32_t(memory_barriers_.size());
    d.pMemoryBarriers = memory_barriers_.data();
    d.imageMemoryBarrierCount = uint32_t(image_barriers_.size());
    d.pImageMemoryBarriers = image_barriers_.data();
    vkCmdPipelineBarrier2(cmd(), &d);
    image_barriers_.clear();
    memory_barriers_.clear();
}

void Gpu::bind_images(VkPipelineBindPoint point, std::initializer_list<Source> sampled, std::initializer_list<Source> storage) {
    Slot& s = now();
    VkDescriptorSet set = VK_NULL_HANDLE;
    if (!s.left) {
        if (!s.pools.empty()) ++s.set_pool;
        if (s.set_pool >= s.pools.size()) {
            const VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, kSetsPerPool * kSampledImages}, {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, kSetsPerPool * kStorageImages}, {VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, kSetsPerPool}};
            VkDescriptorPoolCreateInfo info{.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
            info.maxSets = kSetsPerPool;
            info.poolSizeCount = can_trace() ? 3 : 2;
            info.pPoolSizes = sizes;
            VkDescriptorPool pool;
            if (!check(vkCreateDescriptorPool(device, &info, nullptr, &pool), "vkCreateDescriptorPool")) return;
            s.pools.push_back(pool);
        }
        s.left = kSetsPerPool;
    }
    VkDescriptorSetAllocateInfo info{.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    info.descriptorPool = s.pools[s.set_pool];
    info.descriptorSetCount = 1;
    info.pSetLayouts = &pass_layout_;
    if (!check(vkAllocateDescriptorSets(device, &info, &set), "vkAllocateDescriptorSets")) return;
    --s.left;
    VkDescriptorImageInfo images[kSampledImages + kStorageImages];
    VkWriteDescriptorSet writes[kSampledImages + kStorageImages + 1];
    uint32_t n = 0;
    const auto add = [&](const Source& x, uint32_t binding, VkDescriptorType type, VkImageLayout layout) {
        const Image* i = native(x.image);
        if (!i) return;
        images[n] = {VK_NULL_HANDLE, x.level < 0 ? i->view : i->level[size_t(x.level)], layout};
        writes[n] = {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .pNext = nullptr, .dstSet = set, .dstBinding = binding, .dstArrayElement = 0, .descriptorCount = 1,
                     .descriptorType = type, .pImageInfo = &images[n], .pBufferInfo = nullptr, .pTexelBufferView = nullptr};
        ++n;
    };
    uint32_t b = 0;
    for (const Source& x : sampled) add(x, b++, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, x.image && *x.image ? native(x.image)->layout : VK_IMAGE_LAYOUT_UNDEFINED);
    b = kSampledImages;
    for (const Source& x : storage) add(x, b++, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_IMAGE_LAYOUT_GENERAL);
    const VkWriteDescriptorSetAccelerationStructureKHR structure{.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR, .pNext = nullptr, .accelerationStructureCount = 1, .pAccelerationStructures = &world};
    uint32_t written = n;
    if (world) writes[written++] = {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .pNext = &structure, .dstSet = set, .dstBinding = kSampledImages + kStorageImages, .dstArrayElement = 0, .descriptorCount = 1,
                                    .descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, .pImageInfo = nullptr, .pBufferInfo = nullptr, .pTexelBufferView = nullptr};
    vkUpdateDescriptorSets(device, written, writes, 0, nullptr);
    const VkDescriptorSet sets[] = {s.set, set};
    vkCmdBindDescriptorSets(cmd(), point, layout_, 0, 2, sets, 0, nullptr);
}

VkShaderModule Gpu::module(Shader s) {
    VkShaderModule& m = modules_[size_t(s)];
    if (m) return m;
    const auto code = shader_code(s);
    VkShaderModuleCreateInfo info{.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    info.codeSize = code.size_bytes();
    info.pCode = code.data();
    check(vkCreateShaderModule(device, &info, nullptr, &m), "vkCreateShaderModule");
    return m;
}

bool Gpu::make_ray_pipeline(Pipeline& p, Shader raygen) {
    VkPipelineShaderStageCreateInfo stages[3]{};
    const std::pair<VkShaderStageFlagBits, Shader> parts[3] = {{VK_SHADER_STAGE_RAYGEN_BIT_KHR, raygen}, {VK_SHADER_STAGE_MISS_BIT_KHR, Shader::RayMiss}, {VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR, Shader::RayHit}};
    VkRayTracingShaderGroupCreateInfoKHR groups[3]{};
    for (uint32_t i = 0; i < 3; ++i) {
        stages[i] = {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .pNext = nullptr, .flags = 0, .stage = parts[i].first, .module = module(parts[i].second), .pName = "main", .pSpecializationInfo = nullptr};
        groups[i] = {.sType = VK_STRUCTURE_TYPE_RAY_TRACING_SHADER_GROUP_CREATE_INFO_KHR, .pNext = nullptr, .type = i == 2 ? VK_RAY_TRACING_SHADER_GROUP_TYPE_TRIANGLES_HIT_GROUP_KHR : VK_RAY_TRACING_SHADER_GROUP_TYPE_GENERAL_KHR,
                     .generalShader = i == 2 ? VK_SHADER_UNUSED_KHR : i, .closestHitShader = i == 2 ? i : VK_SHADER_UNUSED_KHR, .anyHitShader = VK_SHADER_UNUSED_KHR, .intersectionShader = VK_SHADER_UNUSED_KHR, .pShaderGroupCaptureReplayHandle = nullptr};
    }
    VkRayTracingPipelineCreateInfoKHR info{.sType = VK_STRUCTURE_TYPE_RAY_TRACING_PIPELINE_CREATE_INFO_KHR};
    info.stageCount = info.groupCount = 3;
    info.pStages = stages;
    info.pGroups = groups;
    info.maxPipelineRayRecursionDepth = 1;
    info.layout = layout_;
    if (!check(vkCreateRayTracingPipelinesKHR(device, VK_NULL_HANDLE, cache_, 1, &info, nullptr, &p.pipeline), "vkCreateRayTracingPipelinesKHR")) return false;
    std::vector<std::byte> handles(size_t(handle_size_) * 3);
    if (!check(vkGetRayTracingShaderGroupHandlesKHR(device, p.pipeline, 0, 3, handles.size(), handles.data()), "vkGetRayTracingShaderGroupHandlesKHR") ||
        !make_buffer(p.table, VkDeviceSize(handle_stride_) * 3, VK_BUFFER_USAGE_SHADER_BINDING_TABLE_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, true, handle_stride_)) return false;
    for (size_t i = 0; i < 3; ++i) std::memcpy(p.table.data + i * handle_stride_, handles.data() + i * handle_size_, handle_size_);
    vmaFlushAllocation(allocator, p.table.memory, 0, VK_WHOLE_SIZE);
    return true;
}
void Gpu::launch(Shader raygen, uint32_t width, uint32_t height) {
    const VkDeviceAddress at = compute_[size_t(raygen)].table.address;
    const VkStridedDeviceAddressRegionKHR gen{at, handle_stride_, handle_stride_}, miss{at + handle_stride_, handle_stride_, handle_stride_}, hit{at + 2 * handle_stride_, handle_stride_, handle_stride_}, none{};
    vkCmdTraceRaysKHR(cmd(), &gen, &miss, &hit, &none, width, height, 1);
}

bool Gpu::make(Pipeline& p, Shader s, bool rays) {
    VkComputePipelineCreateInfo info{.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    info.layout = layout_;
    if (!rays) info.stage = {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .pNext = nullptr, .flags = 0, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = module(s), .pName = "main", .pSpecializationInfo = nullptr};
    if (rays ? !make_ray_pipeline(p, s) : !check(vkCreateComputePipelines(device, cache_, 1, &info, nullptr, &p.pipeline), "vkCreateComputePipelines")) return false;
    ++made_pipelines_;
    return true;
}
bool Gpu::ready(Shader s) {
    Pipeline& p = compute_[size_t(s)];
    return p.pipeline || make(p, s, s == Shader::RaygenSun || s == Shader::RaygenAmbient || s == Shader::RaygenReflect);
}
bool Gpu::start(VkPipelineBindPoint point, Shader s, std::initializer_list<Source> sampled, std::initializer_list<Source> storage) {
    Pipeline& p = compute_[size_t(s)];
    const bool rays = point == VK_PIPELINE_BIND_POINT_RAY_TRACING_KHR;
    if (!p.pipeline && !make(p, s, rays)) return false;
    const VkPipelineStageFlags2 stage = rays ? VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR : VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    for (const Source& x : sampled) if (x.image && *x.image) {
        bool also_written = false;              // one mip level read while another one is written
        for (const Source& y : storage) also_written |= y.image == x.image;
        if (!also_written) sample(*native(x.image), stage);
    }
    for (const Source& x : storage) if (x.image && *x.image)
        use(*native(x.image), VK_IMAGE_LAYOUT_GENERAL, stage, VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT | VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    flush();
    vkCmdBindPipeline(cmd(), point, p.pipeline);
    bind_images(point, sampled, storage);
    return true;
}

void Gpu::begin_rendering(std::initializer_list<ColorTarget> targets, const DepthTarget& depth, uint32_t width, uint32_t height) {
    VkRenderingAttachmentInfo colors[3], d{.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    uint32_t n = 0;
    for (const ColorTarget& t : targets) {
        use(*native(t.image), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, t.clear);
        VkRenderingAttachmentInfo& a = colors[n++];
        a = {.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        a.imageView = native(t.image)->levels > 1 ? native(t.image)->level[0] : native(t.image)->view;
        a.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        a.loadOp = t.clear ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
        a.storeOp = t.discard ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE;
        std::ranges::copy(t.color, a.clearValue.color.float32);
        if (t.resolve) {
            use(*native(t.resolve), VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, true);
            a.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
            a.resolveImageView = native(t.resolve)->view;
            a.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        }
    }
    if (depth.image) {
        use(*native(depth.image), VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
            VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT, depth.clear);
        d.imageView = native(depth.image)->view;
        d.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
        d.loadOp = depth.clear ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
        d.storeOp = depth.discard ? VK_ATTACHMENT_STORE_OP_DONT_CARE : VK_ATTACHMENT_STORE_OP_STORE;
        d.clearValue.depthStencil.depth = depth.value;
    }
    flush();
    VkRenderingInfo info{.sType = VK_STRUCTURE_TYPE_RENDERING_INFO};
    info.renderArea = {{0, 0}, {width, height}};
    info.layerCount = 1;
    info.colorAttachmentCount = n;
    info.pColorAttachments = colors;
    info.pDepthAttachment = depth.image ? &d : nullptr;
    vkCmdBeginRendering(cmd(), &info);
    viewport(0, 0, float(width), float(height));
}
void Gpu::viewport(float x, float y, float w, float h) {
    const VkViewport v{x, y, w, h, 0, 1};
    const VkRect2D area{{int32_t(x), int32_t(y)}, {uint32_t(w), uint32_t(h)}};
    vkCmdSetViewport(cmd(), 0, 1, &v);
    vkCmdSetScissor(cmd(), 0, 1, &area);
}

bool Gpu::bind(const PipelineKey& k) {
    const VkPipeline p = pipeline(k);
    if (p) vkCmdBindPipeline(cmd(), VK_PIPELINE_BIND_POINT_GRAPHICS, p);
    return p != VK_NULL_HANDLE;
}
VkPipeline Gpu::pipeline(const PipelineKey& k) {
    const VkFormat window = k.color[0] == Format::Window ? window_format : VK_FORMAT_UNDEFINED;
    for (const Made& p : pipelines_) if (p.key == k && p.window == window) return p.pipeline;
    VkPipelineShaderStageCreateInfo stages[2]{};
    for (auto& s : stages) { s.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO; s.pName = "main"; }
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = module(k.vertex);
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    if (k.fragment != Shader::Count) stages[1].module = module(k.fragment);
    const VkPipelineVertexInputStateCreateInfo input{.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo assembly{.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo view{.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    view.viewportCount = view.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster{.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.frontFace = VK_FRONT_FACE_CLOCKWISE; // the engine's visible polygons, y pointing down
    raster.lineWidth = 1;
    raster.polygonMode = k.wire ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL;
    raster.depthBiasEnable = k.depth_bias;
    VkPipelineMultisampleStateCreateInfo samples{.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    samples.rasterizationSamples = VkSampleCountFlagBits(k.samples);
    VkPipelineDepthStencilStateCreateInfo depth{.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    VkPipelineColorBlendAttachmentState blends[2]{};
    for (auto& b : blends) {
        b.blendEnable = k.blend;
        b.srcColorBlendFactor = blend_factor(k.src); b.dstColorBlendFactor = blend_factor(k.dst); b.colorBlendOp = VK_BLEND_OP_ADD;
        // Alpha is "how much of what lies below shows through"; opaque draws replace it by 0.
        b.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
        b.dstAlphaBlendFactor = k.alpha_keep == 2 ? VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA : k.alpha_keep && (k.dst == 6 || k.dst == 5) ? blend_factor(k.dst) : VK_BLEND_FACTOR_ONE;
        b.alphaBlendOp = VK_BLEND_OP_ADD;
        b.colorWriteMask = 0xf;
    }
    VkPipelineColorBlendStateCreateInfo blend{.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blend.attachmentCount = k.color_count;
    blend.pAttachments = blends;
    const VkDynamicState states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_CULL_MODE, VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE,
                                     VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE, VK_DYNAMIC_STATE_DEPTH_COMPARE_OP, VK_DYNAMIC_STATE_DEPTH_BIAS};
    VkPipelineDynamicStateCreateInfo dynamic{.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount = k.depth_bias ? 7 : 6;
    dynamic.pDynamicStates = states;
    VkPipelineRenderingCreateInfo rendering{.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    rendering.colorAttachmentCount = k.color_count;
    const VkFormat formats[2] = {window ? window : vulkan_format(k.color[0]), vulkan_format(k.color[1])};
    rendering.pColorAttachmentFormats = formats;
    rendering.depthAttachmentFormat = vulkan_format(k.depth);
    VkGraphicsPipelineCreateInfo info{.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &rendering};
    info.stageCount = k.fragment != Shader::Count ? 2 : 1;
    info.pStages = stages;
    info.pVertexInputState = &input;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &view;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &samples;
    info.pDepthStencilState = &depth;
    info.pColorBlendState = &blend;
    info.pDynamicState = &dynamic;
    info.layout = layout_;
    VkPipeline made = VK_NULL_HANDLE;
    if (!check(vkCreateGraphicsPipelines(device, cache_, 1, &info, nullptr, &made), "vkCreateGraphicsPipelines")) return VK_NULL_HANDLE;
    ++made_pipelines_;
    pipelines_.push_back({k, window, made});
    return made;
}
} // namespace axy::render::vulkan
