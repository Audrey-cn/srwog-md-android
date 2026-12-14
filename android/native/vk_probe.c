// 30-line Vulkan probe: K90 feature level, textureCompressionBC, core extensions.
#include <stdio.h>
#include <string.h>
#include <vulkan/vulkan.h>

int main(void) {
    VkApplicationInfo app = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
                             .pApplicationName = "m0-vk-probe", .apiVersion = VK_API_VERSION_1_0};
    VkInstanceCreateInfo ci = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app};
    VkInstance inst;
    if (vkCreateInstance(&ci, NULL, &inst) != VK_SUCCESS) { puts("vkCreateInstance failed"); return 1; }
    VkPhysicalDevice devs[8]; uint32_t n = 0;
    vkEnumeratePhysicalDevices(inst, &n, devs);
    printf("devices=%u\n", n);
    for (uint32_t i = 0; i < n; i++) {
        VkPhysicalDeviceProperties p; vkGetPhysicalDeviceProperties(devs[i], &p);
        printf("dev=%s api=%u.%u.%u driver=%u.%u.%u\n", p.deviceName,
               VK_VERSION_MAJOR(p.apiVersion), VK_VERSION_MINOR(p.apiVersion), VK_VERSION_PATCH(p.apiVersion),
               VK_VERSION_MAJOR(p.driverVersion), VK_VERSION_MINOR(p.driverVersion), VK_VERSION_PATCH(p.driverVersion));
        VkPhysicalDeviceFeatures f; vkGetPhysicalDeviceFeatures(devs[i], &f);
        printf("textureCompressionBC=%d textureCompressionASTC_LDR=%d\n",
               (int)f.textureCompressionBC, (int)f.textureCompressionASTC_LDR);
        uint32_t en = 0; vkEnumerateDeviceExtensionProperties(devs[i], NULL, &en, NULL);
        printf("extensions=%u\n", en);
        for (uint32_t e = 0; e < en; e++) {
            VkExtensionProperties ep; vkEnumerateDeviceExtensionProperties(devs[i], NULL, &en, &ep);
            if (strstr(ep.extensionName, "texture_compression") || strstr(ep.extensionName, "robustness") ||
                strstr(ep.extensionName, "push_descriptor"))
                printf("  %s (rev %u)\n", ep.extensionName, ep.specVersion);
        }
    }
    vkDestroyInstance(inst, NULL);
    return 0;
}
