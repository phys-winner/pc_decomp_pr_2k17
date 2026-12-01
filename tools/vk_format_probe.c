/* Per-format sampling report of the system Vulkan driver, for the texture cache targets
 * (tools/vk_format_probe.c; built with the NDK and run from adb shell, nothing is installed):
 *
 *   clang --target=aarch64-linux-android30 -O2 vk_format_probe.c -ldl -o vk_format_probe
 *   adb push vk_format_probe /data/local/tmp/ && adb shell /data/local/tmp/vk_format_probe
 *
 * Prints one line per format: optimal-tiling SAMPLED, SAMPLED_FILTER_LINEAR and TRANSFER_DST, and the
 * texture-compression features including textureCompressionASTC_HDR (Vulkan 1.3 or
 * VK_EXT_texture_compression_astc_hdr). */
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

static const struct { int format; const char* name; } FORMATS[] = {
    {131, "BC1_RGB_UNORM"}, {133, "BC1_RGBA_UNORM"}, {134, "BC1_RGBA_SRGB"}, {135, "BC2_UNORM"}, {137, "BC3_UNORM"},
    {138, "BC3_SRGB"}, {139, "BC4_UNORM"}, {141, "BC5_UNORM"}, {142, "BC5_SNORM"}, {143, "BC6H_UFLOAT"}, {145, "BC7_UNORM"},
    {146, "BC7_SRGB"}, {147, "ETC2_R8G8B8_UNORM"}, {151, "ETC2_R8G8B8A8_UNORM"}, {152, "ETC2_R8G8B8A8_SRGB"},
    {153, "EAC_R11_UNORM"}, {154, "EAC_R11_SNORM"}, {155, "EAC_R11G11_UNORM"}, {156, "EAC_R11G11_SNORM"},
    {157, "ASTC_4x4_UNORM"}, {158, "ASTC_4x4_SRGB"}, {165, "ASTC_6x6_UNORM"}, {166, "ASTC_6x6_SRGB"},
    {1000066000, "ASTC_4x4_SFLOAT"}, {1000066004, "ASTC_6x6_SFLOAT"},
    {122, "B10G11R11_UFLOAT"}, {123, "E5B9G9R9_UFLOAT"}, {97, "R16G16B16A16_SFLOAT"},
    {9, "R8_UNORM"}, {10, "R8_SNORM"}, {16, "R8G8_UNORM"}, {17, "R8G8_SNORM"}, {37, "R8G8B8A8_UNORM"}, {43, "R8G8B8A8_SRGB"},
};

int main(void) {
    void* lib = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
    if (!lib) { printf("no libvulkan.so\n"); return 1; }
    PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr");
    PFN_vkCreateInstance create = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
    VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo info = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    info.pApplicationInfo = &app;
    VkInstance instance;
    if (create(&info, NULL, &instance) != VK_SUCCESS) {
        app.apiVersion = VK_API_VERSION_1_1;
        if (create(&info, NULL, &instance) != VK_SUCCESS) { printf("vkCreateInstance failed\n"); return 1; }
    }
#define GET(name) PFN_##name name = (PFN_##name)gipa(instance, #name)
    GET(vkEnumeratePhysicalDevices); GET(vkGetPhysicalDeviceProperties2); GET(vkGetPhysicalDeviceFeatures2);
    GET(vkGetPhysicalDeviceFormatProperties); GET(vkEnumerateDeviceExtensionProperties);
    uint32_t count = 1;
    VkPhysicalDevice device;
    vkEnumeratePhysicalDevices(instance, &count, &device);
    if (!count) { printf("no device\n"); return 1; }
    VkPhysicalDeviceDriverProperties driver = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
    VkPhysicalDeviceProperties2 props = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &driver};
    vkGetPhysicalDeviceProperties2(device, &props);
    printf("device=%s api=%u.%u.%u driverId=%d driver=%s %s\n", props.properties.deviceName,
           VK_VERSION_MAJOR(props.properties.apiVersion), VK_VERSION_MINOR(props.properties.apiVersion),
           VK_VERSION_PATCH(props.properties.apiVersion), driver.driverID, driver.driverName, driver.driverInfo);
    VkPhysicalDeviceTextureCompressionASTCHDRFeatures hdr = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TEXTURE_COMPRESSION_ASTC_HDR_FEATURES};
    VkPhysicalDeviceFeatures2 features = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &hdr};
    vkGetPhysicalDeviceFeatures2(device, &features);
    uint32_t n = 0;
    vkEnumerateDeviceExtensionProperties(device, NULL, &n, NULL);
    VkExtensionProperties ext[512];
    if (n > 512) n = 512;
    vkEnumerateDeviceExtensionProperties(device, NULL, &n, ext);
    int hdr_ext = 0;
    for (uint32_t i = 0; i < n; ++i) if (!strcmp(ext[i].extensionName, "VK_EXT_texture_compression_astc_hdr")) hdr_ext = 1;
    printf("features BC=%u ETC2=%u ASTC_LDR=%u ASTC_HDR=%u ext_astc_hdr=%d\n", features.features.textureCompressionBC,
           features.features.textureCompressionETC2, features.features.textureCompressionASTC_LDR, hdr.textureCompressionASTC_HDR, hdr_ext);
    for (size_t i = 0; i < sizeof FORMATS / sizeof FORMATS[0]; ++i) {
        VkFormatProperties p = {0};
        vkGetPhysicalDeviceFormatProperties(device, (VkFormat)FORMATS[i].format, &p);
        VkFormatFeatureFlags f = p.optimalTilingFeatures;
        printf("format %-22s sampled=%d linear=%d transfer_dst=%d\n", FORMATS[i].name, !!(f & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT),
               !!(f & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT), !!(f & VK_FORMAT_FEATURE_TRANSFER_DST_BIT));
    }
    return 0;
}
