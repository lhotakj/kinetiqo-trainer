#include <vulkan/vulkan.h>
#include <stdio.h>
#include <stdint.h>

int main(int argc, char **argv) {
    VkApplicationInfo app = {0};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "kinetiqo-vulkan-probe";
    app.apiVersion = VK_API_VERSION_1_0;
    VkInstanceCreateInfo info = {0};
    info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    info.pApplicationInfo = &app;
    if (argc > 1 && argv[1][0] == 'r') {
        VkInstance inst = VK_NULL_HANDLE;
        VkResult res = vkCreateInstance(&info, NULL, &inst);
        if (res != VK_SUCCESS) {
            printf("{\"status\":\"skip\",\"reason\":\"vkCreateInstance=%d\"}\n", (int)res);
            return 0;
        }
        uint32_t count = 0;
        vkEnumeratePhysicalDevices(inst, &count, NULL);
        if (count == 0) {
            vkDestroyInstance(inst, NULL);
            printf("{\"status\":\"skip\",\"reason\":\"no_physical_devices\"}\n");
            return 0;
        }
        VkPhysicalDevice dev = VK_NULL_HANDLE;
        uint32_t one = 1;
        vkEnumeratePhysicalDevices(inst, &one, &dev);
        VkPhysicalDeviceProperties props = {0};
        vkGetPhysicalDeviceProperties(dev, &props);
        const char *kind = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? "discrete"
                         : props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? "integrated"
                         : props.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU ? "cpu"
                         : "other";
        printf("{\"status\":\"pass\",\"device\":\"%s\",\"type\":\"%s\"}\n", props.deviceName, kind);
        vkDestroyInstance(inst, NULL);
        return 0;
    }
    (void)&vkCreateInstance;
    return 0;
}
