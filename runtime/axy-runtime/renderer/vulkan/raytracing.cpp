#include "vulkan/raytracing.h"
#include <cstring>

namespace axy::render::vulkan {
namespace {
constexpr uint32_t kCasters = 1, kFloor = 2, kSurroundings = 4, kSpheres = 8; // instance masks, as in shaders/trace.glsl
constexpr VkBufferUsageFlags kStorage = VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
VkDeviceSize align(VkDeviceSize v, VkDeviceSize a) { return (v + a - 1) / a * a; }
}

RayTracing::~RayTracing() {
    for (auto* map : {&shared_, &own_}) for (auto& [key, s] : *map) drop(s);
    drop(world_);
    gpu_.retire(scratch_);
    gpu_.retire(poses_);
}
void RayTracing::drop(Structure& s) { gpu_.retire(s.handle); gpu_.retire(s.memory); s = {}; }
bool RayTracing::ensure(Buffer& b, VkDeviceSize bytes, VkBufferUsageFlags usage, VkDeviceSize alignment) {
    if (b.size >= bytes) return true;
    gpu_.retire(b);
    return gpu_.make_buffer(b, bytes + bytes / 2, usage | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, false, alignment);
}
bool RayTracing::ensure(Structure& s, VkDeviceSize bytes, VkAccelerationStructureTypeKHR type) {
    if (s.handle && s.memory.size >= bytes) return true;
    drop(s);
    if (!gpu_.make_buffer(s.memory, bytes, kStorage, false, 256)) return false;
    VkAccelerationStructureCreateInfoKHR info{.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR};
    info.buffer = s.memory.buffer;
    info.size = bytes;
    info.type = type;
    if (!gpu_.check(vkCreateAccelerationStructureKHR(gpu_.device, &info, nullptr, &s.handle), "vkCreateAccelerationStructureKHR")) return false;
    const VkAccelerationStructureDeviceAddressInfoKHR a{.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR, .pNext = nullptr, .accelerationStructure = s.handle};
    s.address = vkGetAccelerationStructureDeviceAddressKHR(gpu_.device, &a);
    return true;
}

bool RayTracing::build(const Prepared& p, std::span<const DrawData> data, uint64_t tick) {
    const VkCommandBuffer cmd = gpu_.cmd();
    work_.clear(); instances_.clear();
    const auto traced = [](const PreparedDraw& d) {
        return d.now.current && !d.interface && !d.state.blend && d.surface != Surface::Shadow && d.now.current->first_vertex != kNowhere && d.now.current->topology->first_index != kNowhere;
    };
    const auto deforms = [&](const PreparedDraw& d) { return d.now.previous != d.now.current || d.now.current->born + 3 > tick; };
    VkDeviceSize positions = 0;
    for (const PreparedDraw& d : p.draws) if (traced(d) && deforms(d)) positions += align(d.now.current->vertices.size() * 12, 256);
    if (positions && !ensure(poses_, positions, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR, 256)) return false;
    // Everything below overwrites what the previous frame's rays read.
    gpu_.use(poses_, gpu_.ray_stage | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
             VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
             VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR | VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    if (positions && !gpu_.start_compute(Shader::Pose, {}, {})) return false;
    gpu_.flush();

    VkDeviceSize at = 0, scratch = 0;
    for (size_t i = 0; i < p.draws.size(); ++i) {
        const PreparedDraw& d = p.draws[i];
        if (!traced(d)) continue;
        const Mesh& m = *d.now.current;
        const bool own = deforms(d);
        Structure& s = own ? own_[d.identity] : shared_[m.hash];
        VkDeviceAddress vertices = vertices_.address + VkDeviceSize(m.first_vertex) * sizeof(RenderVertex);
        VkDeviceSize stride = sizeof(RenderVertex);
        if (own) {
            struct { VkDeviceAddress target; uint32_t now, before, count; float mix; } push{poses_.address + at, data[i].now, data[i].before, uint32_t(m.vertices.size()), data[i].mix_now};
            gpu_.push(Device::bytes(push));
            vkCmdDispatch(cmd, (push.count + 63) / 64, 1, 1);
            vertices = push.target;
            stride = 12;
            at += align(m.vertices.size() * 12, 256);
        }
        if (own || !s.handle) {
            Work& w = work_.emplace_back();
            w.geometry = {.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
            w.geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
            w.geometry.flags = VK_GEOMETRY_OPAQUE_BIT_KHR;
            auto& t = w.geometry.geometry.triangles;
            t = {.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR};
            t.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
            t.vertexData.deviceAddress = vertices;
            t.vertexStride = stride;
            t.maxVertex = uint32_t(m.vertices.size()) - 1;
            t.indexType = VK_INDEX_TYPE_UINT32;
            t.indexData.deviceAddress = indices_.address + VkDeviceSize(m.topology->first_index) * 4;
            w.info = {.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
            w.info.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
            w.info.flags = own ? VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR | VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR : VkBuildAccelerationStructureFlagsKHR(VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR);
            w.info.geometryCount = 1;
            w.info.pGeometries = &w.geometry;
            const uint32_t triangles = uint32_t(m.topology->indices.size() / 3);
            VkAccelerationStructureBuildSizesInfoKHR sizes{.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
            vkGetAccelerationStructureBuildSizesKHR(gpu_.device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &w.info, &triangles, &sizes);
            const bool refit = own && s.handle && s.topology == m.topology.get() && s.used + 1 == tick && s.refits < 48 && s.memory.size >= sizes.accelerationStructureSize;
            if (!ensure(s, sizes.accelerationStructureSize, VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR)) return false;
            w.info.mode = refit ? VK_BUILD_ACCELERATION_STRUCTURE_MODE_UPDATE_KHR : VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
            w.info.srcAccelerationStructure = refit ? s.handle : VK_NULL_HANDLE;
            w.info.dstAccelerationStructure = s.handle;
            w.range = {triangles, 0, 0, 0};
            w.scratch = scratch;
            scratch += align(refit ? sizes.updateScratchSize : sizes.buildScratchSize, gpu_.scratch_alignment);
            s.refits = refit ? s.refits + 1 : 0;
            s.topology = m.topology.get();
        }
        s.used = tick;
        VkAccelerationStructureInstanceKHR& n = instances_.emplace_back();
        const Vec3 o = d.now.origin;
        n.transform = {{{1, 0, 0, o.x}, {0, 1, 0, o.y}, {0, 0, 1, o.z}}};
        n.instanceCustomIndex = uint32_t(i) & 0xffffff;
        n.mask = d.surface == Surface::Ground ? kFloor : d.backdrop ? kSurroundings : d.round ? kSpheres : kCasters;
        n.instanceShaderBindingTableRecordOffset = 0;
        n.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR;
        n.accelerationStructureReference = s.address;
    }
    for (auto* map : {&shared_, &own_}) std::erase_if(*map, [&](auto& e) { if (e.second.used + 120 >= tick) return false; drop(e.second); return true; });
    if (instances_.empty()) return false;

    const Slice list = gpu_.stream(instances_.size() * sizeof instances_[0], 16);
    if (!list.data) return false;
    std::memcpy(list.data, instances_.data(), instances_.size() * sizeof instances_[0]);
    Work top{};
    top.geometry = {.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
    top.geometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
    top.geometry.geometry.instances = {.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR};
    top.geometry.geometry.instances.data.deviceAddress = list.address;
    top.info = {.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR};
    top.info.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
    top.info.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
    top.info.geometryCount = 1;
    top.info.pGeometries = &top.geometry;
    const uint32_t count = uint32_t(instances_.size()), room = std::max(count, 512u);
    VkAccelerationStructureBuildSizesInfoKHR sizes{.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
    vkGetAccelerationStructureBuildSizesKHR(gpu_.device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &top.info, &room, &sizes);
    if (!ensure(world_, sizes.accelerationStructureSize, VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR) ||
        !ensure(scratch_, std::max(scratch, sizes.buildScratchSize), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, gpu_.scratch_alignment)) return false;

    if (!work_.empty()) {
        gpu_.use(poses_, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_SHADER_READ_BIT);
        gpu_.flush();
        infos_.clear(); ranges_.clear();
        for (Work& w : work_) {                 // addresses inside work_ are final only now
            w.info.pGeometries = &w.geometry;
            w.info.scratchData.deviceAddress = scratch_.address + w.scratch;
            infos_.push_back(w.info);
            ranges_.push_back(&w.range);
        }
        vkCmdBuildAccelerationStructuresKHR(cmd, uint32_t(infos_.size()), infos_.data(), ranges_.data());
    }
    gpu_.use(scratch_, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
             VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR | VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR);
    gpu_.flush();
    top.info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
    top.info.dstAccelerationStructure = world_.handle;
    top.info.scratchData.deviceAddress = scratch_.address;
    top.range = {count, 0, 0, 0};
    const VkAccelerationStructureBuildRangeInfoKHR* range = &top.range;
    vkCmdBuildAccelerationStructuresKHR(cmd, 1, &top.info, &range);
    gpu_.use(scratch_, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR, VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR, gpu_.ray_stage, VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR);
    gpu_.flush();
    return true;
}
} // namespace axy::render::vulkan
