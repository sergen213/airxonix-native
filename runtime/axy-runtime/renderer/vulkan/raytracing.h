#pragma once
// Acceleration structures. Meshes that keep their shape get one structure that is built once and shared by all their
// instances; meshes that deform get one per object, refitted every frame and rebuilt now and then.
#include <unordered_map>
#include "common/scene_data.h"
#include "vulkan/gpu.h"

namespace axy::render::vulkan {
class RayTracing {
public:
    RayTracing(Gpu& gpu, const Buffer& vertices, const Buffer& indices) : gpu_(gpu), vertices_(vertices), indices_(indices) {}
    ~RayTracing();
    // Records the builds for this frame. The frame set (vertices) must be bound for compute. False: nothing to trace.
    bool build(const Prepared&, std::span<const DrawData>, uint64_t tick);
    VkAccelerationStructureKHR world() const { return world_.handle; }
    uint32_t built() const { return uint32_t(work_.size()); } // structures of objects built or refitted in this frame

private:
    struct Structure { VkAccelerationStructureKHR handle = VK_NULL_HANDLE; Buffer memory; VkDeviceAddress address = 0; uint64_t used = 0; const Topology* topology = nullptr; uint32_t refits = 0; };
    struct Work { VkAccelerationStructureGeometryKHR geometry; VkAccelerationStructureBuildGeometryInfoKHR info; VkAccelerationStructureBuildRangeInfoKHR range; VkDeviceSize scratch; };
    bool ensure(Structure&, VkDeviceSize bytes, VkAccelerationStructureTypeKHR);
    void drop(Structure&);
    bool ensure(Buffer&, VkDeviceSize bytes, VkBufferUsageFlags, VkDeviceSize alignment);
    Gpu& gpu_;
    const Buffer &vertices_, &indices_;
    std::unordered_map<uint64_t, Structure> shared_, own_;
    Structure world_;
    Buffer scratch_, poses_;
    std::vector<Work> work_;
    std::vector<VkAccelerationStructureBuildGeometryInfoKHR> infos_;
    std::vector<const VkAccelerationStructureBuildRangeInfoKHR*> ranges_;
    std::vector<VkAccelerationStructureInstanceKHR> instances_;
};
} // namespace axy::render::vulkan
