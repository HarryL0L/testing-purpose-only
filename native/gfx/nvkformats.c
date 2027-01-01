// The window formats a Vulkan app is offered, asked as Payback 3 does: an app of
// Vulkan 1.0, without extensions beyond the surface ones. libvulkan crashed
// there when nalloc said 24-bit colour can be drawn to (see its isSupported).
//
//   nvkformats       exit code 0: asked and answered
//
// Built as nglwindow.c, with the NDK's Vulkan headers and the image's
// libvulkan, libmediandk and libc.
#define VK_USE_PLATFORM_ANDROID_KHR
#include <stdint.h>
#include <stdio.h>
#include <vulkan/vulkan.h>

typedef struct AImageReader AImageReader;
int AImageReader_newWithUsage(int32_t w, int32_t h, int32_t format, uint64_t usage, int32_t max,
                              AImageReader** out);
int AImageReader_getWindow(AImageReader*, struct ANativeWindow** out);

int main() {
  setvbuf(stdout, NULL, _IOLBF, 0);
  const char* ext[] = {"VK_KHR_surface", "VK_KHR_android_surface"};
  VkApplicationInfo app = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
                           .apiVersion = VK_API_VERSION_1_0};
  VkInstanceCreateInfo ci = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
                             .pApplicationInfo = &app,
                             .enabledExtensionCount = 2,
                             .ppEnabledExtensionNames = ext};
  VkInstance vk;
  VkResult r = vkCreateInstance(&ci, NULL, &vk);
  if (r) return printf("vkCreateInstance: %d\n", r), 1;
  uint32_t n = 1;
  VkPhysicalDevice gpu;
  r = vkEnumeratePhysicalDevices(vk, &n, &gpu);
  if (r < 0 || !n) return printf("no GPU: %d\n", r), 1;
  VkPhysicalDeviceProperties p;
  vkGetPhysicalDeviceProperties(gpu, &p);
  printf("%s\n", p.deviceName);

  AImageReader* reader;
  struct ANativeWindow* win;
  if (AImageReader_newWithUsage(64, 64, 1, 1ull << 8 | 1ull << 9, 3, &reader) ||
      AImageReader_getWindow(reader, &win))
    return printf("no window\n"), 1;
  VkAndroidSurfaceCreateInfoKHR si = {.sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR,
                                      .window = win};
  VkSurfaceKHR s;
  r = vkCreateAndroidSurfaceKHR(vk, &si, NULL, &s);
  if (r) return printf("vkCreateAndroidSurfaceKHR: %d\n", r), 1;
  VkSurfaceFormatKHR f[64];
  n = 64;
  r = vkGetPhysicalDeviceSurfaceFormatsKHR(gpu, s, &n, f);
  printf("vkGetPhysicalDeviceSurfaceFormatsKHR: %d, %u formats:", r, n);
  for (uint32_t i = 0; i < n; i++) printf(" %d", f[i].format);
  printf("\n");
  return r != 0 || n < 2;
}
