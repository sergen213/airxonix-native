#pragma once
// The window's images: follows size, vsync and HDR changes, survives a lost surface and a minimised window.
#include "vulkan/gpu.h"

namespace axy::render::vulkan {
class Swapchain {
public:
    Swapchain(Gpu& gpu, SDL_Window* window, bool vsync) : gpu_(gpu), window_(window), vsync_(vsync) {}
    ~Swapchain();
    void set_vsync(bool on) { stale_ |= on != vsync_; vsync_ = on; }
    // hdr is a wish; hdr() tells what the display gave. The nits describe the content to the display.
    void set_hdr(bool on, float peak_nits) { stale_ |= on != want_hdr_ || (on && peak_nits != peak_); want_hdr_ = on; peak_ = peak_nits; }
    bool hdr() const { return hdr_; }
    // With vsync, and where the driver can tell when a picture appears, present() waits for that; else for the end of the GPU's work.
    void set_low_latency(bool on) { low_latency_ = on; }
    // Null when nothing can be shown at the moment. Waits for an image, not for the display.
    Image* acquire();
    // Submits the current frame and shows the acquired image.
    bool present();
    VkFormat format() const { return format_; }

private:
    bool create(int width, int height);
    void destroy();
    Gpu& gpu_;
    SDL_Window* window_;
    bool vsync_, want_hdr_ = false, hdr_ = false, stale_ = true, suboptimal_seen_ = false, low_latency_ = false;
    uint64_t shown_ = 0;                        // id of the last picture given to this swapchain
    float peak_ = 1000;
    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    VkFormat format_ = VK_FORMAT_UNDEFINED;
    std::vector<Image> images_;
    std::vector<VkSemaphore> rendered_;         // per image: free again when that image is acquired again
    std::array<VkSemaphore, kSlots> acquired_{};
    uint32_t index_ = 0;
    int asked_w_ = 0, asked_h_ = 0;
};
} // namespace axy::render::vulkan
