#include "vulkan/api.h"
#include <SDL3/SDL_vulkan.h>
#include <dlfcn.h>
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <format>
#include <vector>
#include "core/log.h"

namespace axy::render::vulkan {
PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr = nullptr;
#define X(n) PFN_##n n = nullptr;
AXY_VK_REQUIRED(X) AXY_VK_OPTIONAL(X)
#undef X

namespace {
using log::Cat;
std::atomic<uint32_t> g_messages{0};
VKAPI_ATTR VkBool32 VKAPI_CALL on_message(VkDebugUtilsMessageSeverityFlagBitsEXT severity, VkDebugUtilsMessageTypeFlagsEXT, const VkDebugUtilsMessengerCallbackDataEXT* data, void*) {
    ++g_messages;
    log::write(severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT ? log::Level::Error : log::Level::Warn, Cat::Renderer, data->pMessage);
    return VK_FALSE;
}
template <class T> T load(VkInstance i, const char* name) { return reinterpret_cast<T>(vkGetInstanceProcAddr(i, name)); }

VkInstance create(bool windowed, std::string& error) {
    if (!vkGetInstanceProcAddr) {
        void* library = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_NODELETE);
        if (library) vkGetInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(library, "vkGetInstanceProcAddr"));
        if (!vkGetInstanceProcAddr) { error = "libvulkan.so.1 was not found"; return VK_NULL_HANDLE; }
    }
    const auto make = load<PFN_vkCreateInstance>(VK_NULL_HANDLE, "vkCreateInstance");
    const auto version_of = load<PFN_vkEnumerateInstanceVersion>(VK_NULL_HANDLE, "vkEnumerateInstanceVersion");
    const auto list_layers = load<PFN_vkEnumerateInstanceLayerProperties>(VK_NULL_HANDLE, "vkEnumerateInstanceLayerProperties");
    const auto list_extensions = load<PFN_vkEnumerateInstanceExtensionProperties>(VK_NULL_HANDLE, "vkEnumerateInstanceExtensionProperties");
    uint32_t version = 0;
    if (version_of) version_of(&version);
    if (!make || !list_layers || !list_extensions || version < VK_API_VERSION_1_3) { error = "the Vulkan loader is older than 1.3"; return VK_NULL_HANDLE; }

    std::vector<const char*> extensions;
    if (windowed) {
        uint32_t count = 0;
        const char* const* wanted = SDL_Vulkan_GetInstanceExtensions(&count);
        if (!wanted) { error = SDL_GetError(); return VK_NULL_HANDLE; }
        extensions.assign(wanted, wanted + count);
        uint32_t n = 0;
        list_extensions(nullptr, &n, nullptr);
        std::vector<VkExtensionProperties> all(n);
        list_extensions(nullptr, &n, all.data());
        if (std::ranges::any_of(all, [](const auto& e) { return !std::strcmp(e.extensionName, VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME); }))
            extensions.push_back(VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME);
    }
    constexpr const char* kLayer = "VK_LAYER_KHRONOS_validation";
    const char* wish = std::getenv("AXY_VK_VALIDATION");
    bool validate = wish && *wish && *wish != '0';
    if (validate) {
        uint32_t n = 0;
        list_layers(&n, nullptr);
        std::vector<VkLayerProperties> layers(n);
        list_layers(&n, layers.data());
        validate = std::ranges::any_of(layers, [](const auto& l) { return !std::strcmp(l.layerName, kLayer); });
        if (!validate) log::warn(Cat::Renderer, "AXY_VK_VALIDATION is set but {} is not installed", kLayer);
    }
    const VkBool32 on = VK_TRUE;
    const VkLayerSettingEXT setting{kLayer, "validate_sync", VK_LAYER_SETTING_TYPE_BOOL32_EXT, 1, &on};
    VkLayerSettingsCreateInfoEXT settings{.sType = VK_STRUCTURE_TYPE_LAYER_SETTINGS_CREATE_INFO_EXT};
    settings.settingCount = 1;
    settings.pSettings = &setting;
    VkApplicationInfo app{.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "axy-runtime";
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo info{.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    info.pApplicationInfo = &app;
    if (validate) {
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
        info.pNext = &settings;
        info.enabledLayerCount = 1;
        info.ppEnabledLayerNames = &kLayer;
    }
    info.enabledExtensionCount = uint32_t(extensions.size());
    info.ppEnabledExtensionNames = extensions.data();
    VkInstance made = VK_NULL_HANDLE;
    if (const VkResult r = make(&info, nullptr, &made); r != VK_SUCCESS) { error = std::format("vkCreateInstance failed: {}", result_name(r)); return VK_NULL_HANDLE; }
    const char* missing = nullptr;
#define X(n) if (!(n = load<PFN_##n>(made, #n))) missing = #n;
    AXY_VK_REQUIRED(X)
#undef X
#define X(n) n = load<PFN_##n>(made, #n);
    AXY_VK_OPTIONAL(X)
#undef X
    if (missing) { error = std::format("the Vulkan loader lacks {}", missing); return VK_NULL_HANDLE; }
    if (validate && vkCreateDebugUtilsMessengerEXT) {
        VkDebugUtilsMessengerCreateInfoEXT messages{.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
        messages.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        messages.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT;
        messages.pfnUserCallback = on_message;
        VkDebugUtilsMessengerEXT messenger;
        vkCreateDebugUtilsMessengerEXT(made, &messages, nullptr, &messenger);
    }
    return made;
}
} // namespace

// Never destroyed: after vkDestroyInstance the NVIDIA Wayland driver (580.196.11) jumps to a null pointer when a swapchain
// made through any other instance is destroyed.
uint32_t validation_messages() { return g_messages; }
VkInstance instance(bool windowed, std::string& error) {
    static VkInstance current = VK_NULL_HANDLE;
    static bool has_surfaces = false;
    if (current && (has_surfaces || !windowed)) return current;
    const VkInstance made = create(windowed, error);
    if (made) { current = made; has_surfaces = windowed; }
    return made;
}

const char* result_name(VkResult r) {
    switch (r) {
    case VK_SUCCESS: return "VK_SUCCESS";
    case VK_TIMEOUT: return "VK_TIMEOUT";
    case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
    case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
    case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
    case VK_ERROR_DEVICE_LOST: return "VK_ERROR_DEVICE_LOST";
    case VK_ERROR_EXTENSION_NOT_PRESENT: return "VK_ERROR_EXTENSION_NOT_PRESENT";
    case VK_ERROR_FEATURE_NOT_PRESENT: return "VK_ERROR_FEATURE_NOT_PRESENT";
    case VK_ERROR_INCOMPATIBLE_DRIVER: return "VK_ERROR_INCOMPATIBLE_DRIVER";
    case VK_ERROR_SURFACE_LOST_KHR: return "VK_ERROR_SURFACE_LOST_KHR";
    case VK_ERROR_OUT_OF_DATE_KHR: return "VK_ERROR_OUT_OF_DATE_KHR";
    default: return "Vulkan error";
    }
}
} // namespace axy::render::vulkan
