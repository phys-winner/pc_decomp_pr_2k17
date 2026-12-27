/* DXGI swap chain object of the native device. */
#pragma once
#include <vector>
#include <unordered_map>
#include "ui_scope.h"
#include "objects.h"

namespace rdvk {
void screenshot_retire();
struct SwapChainObject : Object {
    SwapChainObject() : Object(Kind::SwapChain) {}
    uint64_t hwnd = 0;
    d3d::SWAP_CHAIN_DESC1 desc{};
    uint32_t width = 0, height = 0;
    struct UiDepth { Texture* source = nullptr; Texture* image = nullptr; View* view = nullptr; uint64_t frame = UINT64_MAX; bool can_blit = false; bool synced = false; };
    Texture* ui_image = nullptr;
    View* ui_base_view = nullptr;
    std::unordered_map<uint32_t,View*> ui_views;
    std::vector<UiDepth> ui_depths;
    uint32_t ui_width = 0, ui_height = 0;
    bool ui_active = false, ui_blocked = false;
    bool ui_surface_native = false;
    uint64_t ui_revision = 0, ui_synced = 0;
    uint64_t ui_flagged = 0, ui_redirected = 0, ui_scaled = 0, ui_resolves = 0, ui_back_resolves = 0;
    uint64_t ui_log_ns = 0;
    int ui_percent = 0, ui_native_width = 0, ui_native_height = 0;
    uint32_t ui_trace = 0;
    uint64_t ui_poll_frame = UINT64_MAX;
    std::string ui_trace_property;
    Texture* back = nullptr;            /* the engine's back buffer (GetBuffer(0)) */
    void* window = nullptr;             /* ANativeWindow lease */
    uint64_t generation = 0;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkSwapchainKHR swapchain = VK_NULL_HANDLE;
    uint32_t sync_interval = 1;
    VkPresentModeKHR active_mode = VK_PRESENT_MODE_MAX_ENUM_KHR;
    VkPresentModeKHR unsynced_mode = VK_PRESENT_MODE_FIFO_KHR;
    bool resized = false;
    VkFormat format = VK_FORMAT_UNDEFINED;
    VkColorSpaceKHR color_space = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    VkSurfaceTransformFlagBitsKHR transform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    VkSurfaceTransformFlagBitsKHR requested_transform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    bool prerotate = true;
    std::atomic<bool> suboptimal{false};
    uint64_t next_transform_check = 0;
    std::vector<VkImage> images;
    std::vector<VkSemaphore> rendered;
    VkSemaphore acquire[Gpu::FRAMES + 1] = {};
    uint32_t acquire_index = 0;
    std::atomic<bool> recreate{false};
    /* Swap chain images: the back buffer size (the compositor scales), or the window size when the
     * "Upscaling" row asks for FSR 1, which the presenter then draws from the back buffer. */
    uint32_t out_width = 0, out_height = 0;     /* logical window coordinates */
    uint32_t image_width = 0, image_height = 0; /* physical swapchain coordinates */
    VkRect2D view{};      /* the picture in logical window coordinates; smaller than the window with black bars */
    bool bars = false;
    int upscaler = 0;
    std::vector<VkImageView> views;
    VkImageView back_view = VK_NULL_HANDLE;
};
SwapChainObject* ui_chain(Resource* resource);
SwapChainObject* ui_depth_chain(Resource* resource);
void ui_release(SwapChainObject* chain);
Texture* ui_attachment(uint32_t w, uint32_t h, uint32_t dxgi, VkFormat format, VkImageAspectFlags aspect);
View* ui_attachment_view(Texture* image, Kind kind, uint32_t dxgi, VkFormat format, bool ro_depth = false, bool ro_stencil = false);
SwapChainObject* swapchain_create(uint64_t hwnd, const d3d::SWAP_CHAIN_DESC1& desc);
uint32_t swapchain_resize(SwapChainObject* s, uint32_t width, uint32_t height, uint32_t format);
}  // namespace rdvk
