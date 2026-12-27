// Offscreen test compiled by test_present_rotation.py. Run one process per Vulkan ICD.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <algorithm>
#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "rdvk_shaders.h"

#define CHECK(call) do { VkResult r = (call); if (r != VK_SUCCESS) { \
    fprintf(stderr, "%s returned %d\n", #call, int(r)); exit(1); } } while (0)
#define VK_CALLS(X) \
    X(EnumeratePhysicalDevices) X(GetPhysicalDeviceFeatures2) X(GetPhysicalDeviceProperties) \
    X(GetPhysicalDeviceMemoryProperties) X(GetPhysicalDeviceQueueFamilyProperties) X(CreateDevice) \
    X(GetDeviceQueue) X(CreateCommandPool) X(AllocateCommandBuffers) X(ResetCommandBuffer) \
    X(BeginCommandBuffer) X(EndCommandBuffer) X(QueueSubmit) X(QueueWaitIdle) \
    X(CreateBuffer) X(GetBufferMemoryRequirements) X(BindBufferMemory) X(AllocateMemory) X(MapMemory) \
    X(CreateImage) X(GetImageMemoryRequirements) X(BindImageMemory) X(CreateImageView) \
    X(CmdCopyBufferToImage) X(CmdCopyImageToBuffer) X(CmdPipelineBarrier) \
    X(CreateShaderModule) X(CreateSampler) X(CreatePipelineLayout) X(CreateGraphicsPipelines) \
    X(DestroyShaderModule) X(DestroySampler) X(DestroyPipelineLayout) X(DestroyPipeline) X(DestroyDescriptorSetLayout) \
    X(CreateDescriptorSetLayout) X(CreateDescriptorPool) X(DestroyDescriptorPool) X(AllocateDescriptorSets) X(UpdateDescriptorSets) X(CmdBindDescriptorSets) \
    X(CmdBeginRendering) X(CmdEndRendering) X(CmdDraw) X(CmdBindPipeline) X(CmdPushConstants) X(CmdSetViewport) X(CmdSetScissor)

struct Gpu {
    static constexpr unsigned FRAMES = 8;
    uint64_t serial() const { return 1; }
    VkDevice device;
    VkPhysicalDevice physical;
    struct { bool push_descriptor = false, shader_float16 = false; } caps;
    template<class F> void defer(F f) { f(); } // All draws wait for completion.
} gpu;

static VkSurfaceCapabilitiesKHR caps;
static int queries;
static uint64_t ticks;
static uint64_t now_ns() { return ticks; }
struct SwapChainObject {
    std::atomic<bool> suboptimal{true};
    bool prerotate = true, swapchain = true, resized = false;
    uint64_t next_transform_check = 0;
    VkSurfaceKHR surface{};
    VkSurfaceTransformFlagBitsKHR transform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    VkSurfaceTransformFlagBitsKHR requested_transform = VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR;
};

static struct {
    PFN_vkCmdPushDescriptorSetKHR vkCmdPushDescriptorSetKHR = nullptr;
#define DECL(name) PFN_vk##name vk##name;
    VK_CALLS(DECL)
#undef DECL
    VkResult vkGetPhysicalDeviceSurfaceCapabilitiesKHR(VkPhysicalDevice, VkSurfaceKHR, VkSurfaceCapabilitiesKHR* out) {
        ++queries;
        *out = caps;
        return VK_SUCCESS;
    }
} vk;

namespace rdvk {
static bool a8xx_fsr_half(bool enabled) { return enabled; }
static void log(const char*, ...) {}
#include "present_fit.h"
#include "present_test.inc"
}
using namespace rdvk;

static void check_wsi() {
    SwapChainObject s;
    caps.currentTransform = VK_SURFACE_TRANSFORM_ROTATE_90_BIT_KHR;
    caps.supportedTransforms = 0x1ff;
    assert(requested_transform(caps,false) == VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR);
    // Identity retry after a failed 90-degree create: no churn on repeated SUBOPTIMAL.
    assert(shader_transform(&s) == 0);
    check_transform(&s);
    assert(!s.resized && queries == 1);
    caps.currentTransform = VK_SURFACE_TRANSFORM_ROTATE_270_BIT_KHR;
    s.suboptimal = true;
    check_transform(&s);
    assert(!s.resized && queries == 1);
    ticks += 500000000;
    check_transform(&s);
    assert(s.resized && queries == 2);
    caps.supportedTransforms = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    assert(requested_transform(caps,true) == VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR);
    caps.currentTransform = VK_SURFACE_TRANSFORM_HORIZONTAL_MIRROR_ROTATE_90_BIT_KHR;
    caps.supportedTransforms = 0x1ff;
    assert(requested_transform(caps,true) == VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR);
}

static VkCommandBuffer cmd;
static VkQueue queue;
static VkPhysicalDeviceMemoryProperties memory;
static bool init(const char* dll) {
    auto lib = LoadLibraryA(dll);
    if (!lib) return false;
    auto negotiate = (VkResult(*)(uint32_t*))GetProcAddress(lib,"vk_icdNegotiateLoaderICDInterfaceVersion");
    uint32_t version = 5;
    if (negotiate) CHECK(negotiate(&version));
    auto get = (PFN_vkGetInstanceProcAddr)GetProcAddress(lib,"vk_icdGetInstanceProcAddr");
    if (!get) get = (PFN_vkGetInstanceProcAddr)GetProcAddress(lib,"vkGetInstanceProcAddr");
    assert(get);
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ci.pApplicationInfo = &app;
    VkInstance instance;
    auto create = (PFN_vkCreateInstance)get(nullptr,"vkCreateInstance");
    if (create(&ci,nullptr,&instance) != VK_SUCCESS) return false;
#define LOAD(name) vk.vk##name = (PFN_vk##name)get(instance,"vk" #name); if (!vk.vk##name) return false;
    VK_CALLS(LOAD)
#undef LOAD
    uint32_t n = 1;
    VkResult result = vk.vkEnumeratePhysicalDevices(instance,&n,&gpu.physical);
    if (result < 0 || !n) return false;
    VkPhysicalDeviceProperties props;
    vk.vkGetPhysicalDeviceProperties(gpu.physical,&props);
    VkPhysicalDeviceDynamicRenderingFeatures rendering{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES};
    VkPhysicalDeviceShaderFloat16Int8Features half{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT16_INT8_FEATURES,&rendering};
    VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,&half};
    vk.vkGetPhysicalDeviceFeatures2(gpu.physical,&features);
    printf("%s fp16=%u dynamic=%u\n", props.deviceName, half.shaderFloat16, rendering.dynamicRendering);
    if (!rendering.dynamicRendering || props.apiVersion < VK_API_VERSION_1_3) return false;
    gpu.caps.shader_float16 = half.shaderFloat16;
    vk.vkGetPhysicalDeviceMemoryProperties(gpu.physical,&memory);
    VkQueueFamilyProperties families[32];
    n = 32;
    vk.vkGetPhysicalDeviceQueueFamilyProperties(gpu.physical,&n,families);
    float priority = 1;
    VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    while (q.queueFamilyIndex < n && !(families[q.queueFamilyIndex].queueFlags & VK_QUEUE_GRAPHICS_BIT)) ++q.queueFamilyIndex;
    assert(q.queueFamilyIndex < n);
    q.queueCount = 1;
    q.pQueuePriorities = &priority;
    VkDeviceCreateInfo device{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,&features};
    device.queueCreateInfoCount = 1;
    device.pQueueCreateInfos = &q;
    CHECK(vk.vkCreateDevice(gpu.physical,&device,nullptr,&gpu.device));
    vk.vkGetDeviceQueue(gpu.device,q.queueFamilyIndex,0,&queue);
    VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pc.queueFamilyIndex = q.queueFamilyIndex;
    pc.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    VkCommandBufferAllocateInfo ac{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    CHECK(vk.vkCreateCommandPool(gpu.device,&pc,nullptr,&ac.commandPool));
    ac.commandBufferCount = 1;
    CHECK(vk.vkAllocateCommandBuffers(gpu.device,&ac,&cmd));
    return true;
}

static VkDeviceMemory allocate(VkMemoryRequirements req, VkMemoryPropertyFlags flags) {
    VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    a.allocationSize = req.size;
    for (unsigned i = 0; i < memory.memoryTypeCount; ++i) {
        if ((req.memoryTypeBits & (1u<<i)) && (memory.memoryTypes[i].propertyFlags & flags) == flags) {
            a.memoryTypeIndex = i;
            VkDeviceMemory mem;
            CHECK(vk.vkAllocateMemory(gpu.device,&a,nullptr,&mem));
            return mem;
        }
    }
    abort();
}
constexpr auto format = VK_FORMAT_R8G8B8A8_UNORM;
struct Image {
    VkImage image;
    VkImageView view;
    VkBufferImageCopy copy{};
    Image(unsigned w, unsigned h, VkFormat image_format = format) {
        VkImageCreateInfo i{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        i.imageType = VK_IMAGE_TYPE_2D;
        i.format = image_format;
        i.extent = {w,h,1};
        i.mipLevels = i.arrayLayers = 1;
        i.samples = VK_SAMPLE_COUNT_1_BIT;
        i.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                  VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        CHECK(vk.vkCreateImage(gpu.device,&i,nullptr,&image));
        VkMemoryRequirements req;
        vk.vkGetImageMemoryRequirements(gpu.device,image,&req);
        CHECK(vk.vkBindImageMemory(gpu.device,image,allocate(req,0),0));
        VkImageViewCreateInfo v{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        v.image = image;
        v.viewType = VK_IMAGE_VIEW_TYPE_2D;
        v.format = image_format;
        v.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        CHECK(vk.vkCreateImageView(gpu.device,&v,nullptr,&view));
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
        copy.imageExtent = i.extent;
    }
    void transition(VkImageLayout from, VkImageLayout to) {
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        b.image = image;
        b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
        b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
        b.oldLayout = from;
        b.newLayout = to;
        b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        vk.vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                                0,0,nullptr,0,nullptr,1,&b);
    }
};
static void begin() {
    CHECK(vk.vkResetCommandBuffer(cmd,0));
    VkCommandBufferBeginInfo info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    CHECK(vk.vkBeginCommandBuffer(cmd,&info));
}
static void finish() {
    CHECK(vk.vkEndCommandBuffer(cmd));
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &cmd;
    CHECK(vk.vkQueueSubmit(queue,1,&submit,VK_NULL_HANDLE));
    CHECK(vk.vkQueueWaitIdle(queue));
}

static int compare(unsigned w, unsigned h, unsigned sw, unsigned sh, bool plain, bool edge, VkFilter filter,
                   VkFormat source_format = format) {
    const unsigned bytes = 4*w*h;
    VkBufferCreateInfo b{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    b.size = bytes;
    b.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VkBuffer buffer;
    CHECK(vk.vkCreateBuffer(gpu.device,&b,nullptr,&buffer));
    VkMemoryRequirements req;
    vk.vkGetBufferMemoryRequirements(gpu.device,buffer,&req);
    auto mem = allocate(req,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    CHECK(vk.vkBindBufferMemory(gpu.device,buffer,mem,0));
    void* ptr;
    CHECK(vk.vkMapMemory(gpu.device,mem,0,VK_WHOLE_SIZE,0,&ptr));
    auto pixels = static_cast<uint32_t*>(ptr);
    auto reference = new uint32_t[w*h];
    Image src(sw,sh,source_format), normal(w,h), quarter(h,w);
    uint32_t seed = 43;
    for (unsigned i=0; i<sw*sh; ++i) pixels[i] = seed = seed*1664525u+1013904223u;
    if (sw == w && sh == h) memcpy(reference,pixels,bytes);
    if (source_format == VK_FORMAT_B8G8R8A8_UNORM) {
        for (unsigned i=0; i<w*h; ++i) {
            auto c = reference[i];
            reference[i] = (c & 0xff00ff00u) | ((c & 255u) << 16) | ((c >> 16) & 255u);
        }
    }
    begin();
    src.transition(VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    vk.vkCmdCopyBufferToImage(cmd,buffer,src.image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&src.copy);
    src.transition(VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    finish();
    int errors = 0;
    for (unsigned t : {1u,2u,4u,8u}) {
        auto transform = VkSurfaceTransformFlagBitsKHR(t);
        auto extent = image_extent({w,h},transform);
        auto& dst = t == 2 || t == 8 ? quarter : normal;
        assert(extent.width == dst.copy.imageExtent.width && extent.height == dst.copy.imageExtent.height);
        assert(fsr_ready(format,w,h,edge,false,transform,plain));
        auto& pass = plain ? rotate_pass : edge ? sgsr : fsr;
        assert(pass.transform == transform);
        begin();
        dst.transition(VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        spatial_draw(cmd,pass,src.view,sw,sh,dst.view,extent.width,extent.height,filter);
        dst.transition(VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        vk.vkCmdCopyImageToBuffer(cmd,dst.image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,buffer,1,&dst.copy);
        finish();
        if (t == 1 && (sw != w || sh != h)) memcpy(reference,pixels,bytes);
        assert(reference[0] != reference[w*h-1]);
        for (unsigned y=0; y<h; ++y) for (unsigned x=0; x<w; ++x) {
            auto index = screenshot_index(x,y,extent,transform);
            assert(index < w*h);
            if (pixels[index] != reference[y*w+x] && !errors++)
                fprintf(stderr,"first diff t=%u (%u,%u): %08x vs %08x\n",t,x,y,pixels[index],reference[y*w+x]);
        }
    }
    delete[] reference;
    printf("%s %ux%u -> %ux%u source=%d half=%d errors=%d\n",plain ? (filter ? "linear" : "nearest") : edge ? "sgsr" : "fsr",
           sw,sh,w,h,int(source_format),int(!plain && gpu.caps.shader_float16),errors);
    return errors;
}

/* A window of another shape: the picture (pw x ph) in the middle, black around it, in all four rotations. */
static int bars(unsigned ww, unsigned wh, unsigned gw, unsigned gh) {
    int x, y, pw, ph;
    assert(prey_present_fit(int(ww),int(wh),int(gw),int(gh),&x,&y,&pw,&ph));
    const VkRect2D view{{x,y},{unsigned(pw),unsigned(ph)}};
    const unsigned bytes = 4*std::max(ww*wh,gw*gh);
    VkBufferCreateInfo b{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    b.size = bytes; b.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VkBuffer buffer; CHECK(vk.vkCreateBuffer(gpu.device,&b,nullptr,&buffer));
    VkMemoryRequirements req; vk.vkGetBufferMemoryRequirements(gpu.device,buffer,&req);
    auto mem = allocate(req,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    CHECK(vk.vkBindBufferMemory(gpu.device,buffer,mem,0));
    void* ptr; CHECK(vk.vkMapMemory(gpu.device,mem,0,VK_WHOLE_SIZE,0,&ptr));
    auto pixels = static_cast<uint32_t*>(ptr);
    Image src(gw,gh,format), plain{view.extent.width,view.extent.height}, normal(ww,wh), quarter(wh,ww);
    uint32_t seed = 7;
    for (unsigned i=0; i<gw*gh; ++i) pixels[i] = (seed = seed*1664525u+1013904223u) | 0xff010101u;
    begin();
    src.transition(VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    vk.vkCmdCopyBufferToImage(cmd,buffer,src.image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&src.copy);
    src.transition(VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    finish();
    /* The reference: the picture alone, drawn into an image of its own size. */
    assert(fsr_ready(format,unsigned(pw),unsigned(ph),false,false,1,true));
    begin();
    plain.transition(VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    spatial_draw(cmd,rotate_pass,src.view,gw,gh,plain.view,unsigned(pw),unsigned(ph));
    plain.transition(VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    vk.vkCmdCopyImageToBuffer(cmd,plain.image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,buffer,1,&plain.copy);
    finish();
    auto reference = new uint32_t[pw*ph];
    memcpy(reference,pixels,4u*pw*ph);
    int errors = 0;
    for (unsigned t : {1u,2u,4u,8u}) {
        auto transform = VkSurfaceTransformFlagBitsKHR(t);
        auto extent = image_extent({ww,wh},transform);
        auto& dst = t == 2 || t == 8 ? quarter : normal;
        const VkRect2D rect = image_view_rect(view,extent,transform);
        assert(fsr_ready(format,unsigned(pw),unsigned(ph),false,false,transform,true));
        begin();
        dst.transition(VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        spatial_draw(cmd,rotate_pass,src.view,gw,gh,dst.view,extent.width,extent.height,VK_FILTER_LINEAR,&rect);
        dst.transition(VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        vk.vkCmdCopyImageToBuffer(cmd,dst.image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,buffer,1,&dst.copy);
        finish();
        /* Uneven bars may lie one pixel further on the other side when the image is turned. */
        const auto turned = image_extent(view.extent,transform);
        unsigned black = 0;
        for (unsigned i=0; i<ww*wh; ++i) {
            const unsigned px = i % extent.width, py = i / extent.width;
            const bool in = px >= unsigned(rect.offset.x) && px < rect.offset.x+turned.width &&
                            py >= unsigned(rect.offset.y) && py < rect.offset.y+turned.height;
            if (!in) { ++black; if (pixels[i] && !errors++) fprintf(stderr,"bar not black t=%u %u,%u %08x\n",t,px,py,pixels[i]); }
        }
        assert(black == ww*wh-unsigned(pw*ph) && black);
        for (unsigned v=0; v<unsigned(ph); ++v) for (unsigned u=0; u<unsigned(pw); ++u) {
            const auto k = screenshot_index(u,v,turned,transform);
            const auto got = pixels[(k/turned.width+rect.offset.y)*extent.width + k%turned.width+rect.offset.x];
            if (got != reference[v*pw+u] && !errors++)
                fprintf(stderr,"first diff t=%u (%u,%u): %08x vs %08x\n",t,u,v,got,reference[v*pw+u]);
        }
    }
    delete[] reference;
    printf("bars %ux%u in %ux%u -> %d,%d %dx%d errors=%d\n",gw,gh,ww,wh,x,y,pw,ph,errors);
    return errors;
}

int main(int argc, char** argv) {
    check_wsi();
    if (argc != 2 || !init(argv[1])) return 77;
    int errors = compare(79,37,79,37,true,false,VK_FILTER_LINEAR);
    errors += compare(79,37,79,37,true,false,VK_FILTER_LINEAR,VK_FORMAT_B8G8R8A8_UNORM);
    errors += compare(79,37,41,23,true,false,VK_FILTER_LINEAR,VK_FORMAT_R8G8B8A8_SRGB);
    errors += compare(79,37,41,23,true,false,VK_FILTER_LINEAR);
    errors += compare(79,37,41,23,true,false,VK_FILTER_NEAREST);
    errors += bars(113,108,120,54);   /* split screen, a tenth of the real size */
    errors += bars(240,54,96,54);     /* bars left and right */
    errors += bars(120,109,120,54);   /* the picture 1:1, bars of unequal height */
    errors += bars(131,54,120,54);
    const bool half = gpu.caps.shader_float16;
    for (int i=0; i<=int(half); ++i) {
        gpu.caps.shader_float16 = i;
        fsr = sgsr = FsrPass{};
        errors += compare(79,37,41,23,false,false,VK_FILTER_LINEAR);
        errors += compare(79,37,41,23,false,true,VK_FILTER_LINEAR);
    }
    return errors != 0;
}
