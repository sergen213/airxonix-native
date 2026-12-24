#include "vulkan/swapchain.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <algorithm>
#include "core/log.h"

namespace axy::render::vulkan {
using log::Cat;
namespace { constexpr uint64_t kAcquireTimeout = 100'000'000; } // ns; an occluded FIFO window may never get an image back

Swapchain::~Swapchain() {
    if (!gpu_.device) return;
    gpu_.wait_idle();
    destroy();
    for (VkSemaphore s : acquired_) vkDestroySemaphore(gpu_.device, s, nullptr);
}
void Swapchain::destroy() {
    for (Image& i : images_) vkDestroyImageView(gpu_.device, i.view, nullptr);
    images_.clear();
    for (VkSemaphore s : rendered_) vkDestroySemaphore(gpu_.device, s, nullptr);
    rendered_.clear();
    if (swapchain_) vkDestroySwapchainKHR(gpu_.device, swapchain_, nullptr);
    swapchain_ = VK_NULL_HANDLE;
}

bool Swapchain::create(int w, int h) {
    VkSurfaceCapabilitiesKHR caps;
    VkResult r = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu_.physical, gpu_.surface, &caps);
    if (r == VK_ERROR_SURFACE_LOST_KHR) {
        gpu_.wait_idle();
        destroy();
        SDL_Vulkan_DestroySurface(gpu_.vk_instance, gpu_.surface, nullptr);
        gpu_.surface = VK_NULL_HANDLE;
        if (!SDL_Vulkan_CreateSurface(window_, gpu_.vk_instance, nullptr, &gpu_.surface)) { log::error(Cat::Renderer, "the window surface is gone: {}", SDL_GetError()); return false; }
        r = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu_.physical, gpu_.surface, &caps);
    }
    if (!gpu_.check(r, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR")) return false;
    VkExtent2D extent = caps.currentExtent;
    if (extent.width == UINT32_MAX)
        extent = {std::clamp(uint32_t(w), caps.minImageExtent.width, caps.maxImageExtent.width), std::clamp(uint32_t(h), caps.minImageExtent.height, caps.maxImageExtent.height)};
    if (!extent.width || !extent.height) return false; // minimised

    uint32_t count = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(gpu_.physical, gpu_.surface, &count, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(count);
    vkGetPhysicalDeviceSurfaceFormatsKHR(gpu_.physical, gpu_.surface, &count, formats.data());
    VkSurfaceFormatKHR format{};
    const auto find = [&](std::initializer_list<VkFormat> wanted, VkColorSpaceKHR space) {
        for (const VkFormat f : wanted) for (const auto& x : formats) if (x.format == f && x.colorSpace == space) { format = x; return true; }
        return false;
    };
    // UNORM everywhere: the present shader writes the display encoding itself.
    hdr_ = want_hdr_ && find({VK_FORMAT_A2B10G10R10_UNORM_PACK32, VK_FORMAT_A2R10G10B10_UNORM_PACK32, VK_FORMAT_R16G16B16A16_SFLOAT}, VK_COLOR_SPACE_HDR10_ST2084_EXT);
    if (want_hdr_ && !hdr_) log::info(Cat::Renderer, "HDR10 is not offered for this window; using SDR");
    if (!hdr_ && !find({VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_A8B8G8R8_UNORM_PACK32, VK_FORMAT_A2B10G10R10_UNORM_PACK32, VK_FORMAT_A2R10G10B10_UNORM_PACK32}, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)) {
        log::error(Cat::Renderer, "the window offers no plain RGB format");
        return false;
    }
    vkGetPhysicalDeviceSurfacePresentModesKHR(gpu_.physical, gpu_.surface, &count, nullptr);
    std::vector<VkPresentModeKHR> modes(count);
    vkGetPhysicalDeviceSurfacePresentModesKHR(gpu_.physical, gpu_.surface, &count, modes.data());
    VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
    if (!vsync_) for (const VkPresentModeKHR m : {VK_PRESENT_MODE_MAILBOX_KHR, VK_PRESENT_MODE_IMMEDIATE_KHR}) if (std::ranges::contains(modes, m)) { mode = m; break; }
    uint32_t wanted = std::max(caps.minImageCount, mode == VK_PRESENT_MODE_MAILBOX_KHR ? 4u : 3u);
    if (caps.maxImageCount) wanted = std::min(wanted, caps.maxImageCount);

    gpu_.wait_idle();
    if (gpu_.lost()) return false;
    VkSwapchainCreateInfoKHR info{.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    info.surface = gpu_.surface;
    info.minImageCount = wanted;
    info.imageFormat = format.format;
    info.imageColorSpace = format.colorSpace;
    info.imageExtent = extent;
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    info.preTransform = caps.currentTransform;
    info.compositeAlpha = caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    info.presentMode = mode;
    info.clipped = VK_TRUE;
    info.oldSwapchain = swapchain_;
    VkSwapchainKHR made = VK_NULL_HANDLE;
    r = vkCreateSwapchainKHR(gpu_.device, &info, nullptr, &made);
    destroy();
    if (!gpu_.check(r, "vkCreateSwapchainKHR")) return false;
    swapchain_ = made;
    shown_ = 0;
    format_ = gpu_.window_format = format.format;
    vkGetSwapchainImagesKHR(gpu_.device, swapchain_, &count, nullptr);
    std::vector<VkImage> handles(count);
    vkGetSwapchainImagesKHR(gpu_.device, swapchain_, &count, handles.data());
    const VkSemaphoreCreateInfo semaphore{.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    for (VkImage handle : handles) {
        Image i;
        i.image = handle; i.format = format_; i.width = extent.width; i.height = extent.height;
        VkImageViewCreateInfo view{.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = handle;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = format_;
        view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VkSemaphore s = VK_NULL_HANDLE;
        const bool ok = gpu_.check(vkCreateImageView(gpu_.device, &view, nullptr, &i.view), "vkCreateImageView") && gpu_.check(vkCreateSemaphore(gpu_.device, &semaphore, nullptr, &s), "vkCreateSemaphore");
        images_.push_back(i);
        rendered_.push_back(s);
        if (!ok) { destroy(); return false; }
    }
    if (hdr_ && vkSetHdrMetadataEXT) {
        VkHdrMetadataEXT m{.sType = VK_STRUCTURE_TYPE_HDR_METADATA_EXT};
        m.displayPrimaryRed = {0.708f, 0.292f}; m.displayPrimaryGreen = {0.170f, 0.797f}; m.displayPrimaryBlue = {0.131f, 0.046f}; m.whitePoint = {0.3127f, 0.3290f};
        m.maxLuminance = m.maxContentLightLevel = peak_;
        m.minLuminance = 0.001f;
        m.maxFrameAverageLightLevel = peak_ * 0.4f;
        vkSetHdrMetadataEXT(gpu_.device, 1, &swapchain_, &m);
    }
    for (VkSemaphore& s : acquired_) if (!s && !gpu_.check(vkCreateSemaphore(gpu_.device, &semaphore, nullptr, &s), "vkCreateSemaphore")) return false;
    asked_w_ = w; asked_h_ = h;
    stale_ = false;
    log::debug(Cat::Renderer, "swapchain {}x{}, {} images, format {}, present mode {}{}", extent.width, extent.height, count, int(format_), int(mode), hdr_ ? ", HDR10" : "");
    return true;
}

Image* Swapchain::acquire() {
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(window_, &w, &h);
    // SDL_WINDOW_MINIMIZED is not consulted: on Wayland SDL 3.4 leaves it set after the window is back.
    if (w <= 0 || h <= 0) return nullptr;
    if (w != asked_w_ || h != asked_h_) suboptimal_seen_ = false;
    for (int attempt = 0; attempt < 3; ++attempt) {
        if ((!swapchain_ || stale_ || w != asked_w_ || h != asked_h_) && !create(w, h)) return nullptr;
        const VkResult r = vkAcquireNextImageKHR(gpu_.device, swapchain_, kAcquireTimeout, acquired_[gpu_.slot()], VK_NULL_HANDLE, &index_);
        if (r == VK_TIMEOUT || r == VK_NOT_READY) return nullptr;
        if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_ERROR_SURFACE_LOST_KHR) { stale_ = true; continue; }
        if (!gpu_.check(r, "vkAcquireNextImageKHR")) return nullptr;
        Image& i = images_[index_];
        i.layout = VK_IMAGE_LAYOUT_UNDEFINED;
        i.stages = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT; // where the acquire semaphore is waited for
        i.access = 0;
        i.written = false;
        return &i;
    }
    return nullptr;                             // the window changes faster than it can be followed; the next frame tries again
}
bool Swapchain::present() {
    gpu_.use(images_[index_], VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_2_NONE, 0);
    if (!gpu_.submit(acquired_[gpu_.slot()], rendered_[index_])) return false;
    VkPresentInfoKHR info{.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    info.waitSemaphoreCount = 1;
    info.pWaitSemaphores = &rendered_[index_];
    info.swapchainCount = 1;
    info.pSwapchains = &swapchain_;
    info.pImageIndices = &index_;
    ++shown_;
    const VkPresentIdKHR id{.sType = VK_STRUCTURE_TYPE_PRESENT_ID_KHR, .pNext = nullptr, .swapchainCount = 1, .pPresentIds = &shown_};
    if (gpu_.present_wait) info.pNext = &id;
    const VkResult r = vkQueuePresentKHR(gpu_.queue, &info);
    if (low_latency_ && (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR)) {
        // Without vsync the next picture replaces this one, so waiting for the display would only cap the frame rate.
        if (!gpu_.present_wait || !vsync_) gpu_.wait_idle_slot();
        // A hidden window may never show its picture; the result is only a hint about time.
        else if (vkWaitForPresentKHR(gpu_.device, swapchain_, shown_, 50'000'000) == VK_ERROR_OUT_OF_DATE_KHR) stale_ = true;
    }
    if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_ERROR_SURFACE_LOST_KHR) stale_ = true;
    else if (r == VK_SUBOPTIMAL_KHR) { stale_ |= !suboptimal_seen_; suboptimal_seen_ = true; } // some drivers report it forever: rebuild once per size
    else return gpu_.check(r, "vkQueuePresentKHR");
    return true;
}
} // namespace axy::render::vulkan
