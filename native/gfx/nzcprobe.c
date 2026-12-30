// nzcprobe: can Android 17's GPU driver draw into a buffer of the phone's?
//
//   nzcprobe DRIVER.so FD WIDTH HEIGHT STRIDE_BYTES     (FD: inherited, a dma-buf)
//
// Imports it as a linear RGBA image, clears it to (51, 102, 153, 255), and
// waits. The app (zcprobe.h) made the buffer and reads it afterwards. Like
// nvkprobe it loads the driver itself. Prints one line per step.
#define VK_NO_PROTOTYPES
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>

#define STEP(what, call)                                            \
  do {                                                              \
    VkResult r_ = (call);                                           \
    if (r_ != VK_SUCCESS) {                                         \
      printf("driver: FAIL %s: %d\n", what, r_);                    \
      return 1;                                                     \
    }                                                               \
  } while (0)
#define INST(name) PFN_##name name = (PFN_##name)gipa(inst, #name)
#define DEV(name) PFN_##name name = (PFN_##name)vkGetDeviceProcAddr(dev, #name)

typedef PFN_vkVoidFunction (*Gipa)(VkInstance, const char*);

int main(int argc, char** argv) {
  setvbuf(stdout, NULL, _IOLBF, 0);
  if (argc != 6) return 2;
  int fd = atoi(argv[2]);
  uint32_t w = atoi(argv[3]), h = atoi(argv[4]), pitch = atoi(argv[5]);
  void* lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  if (!lib) {
    printf("driver: FAIL dlopen: %s\n", dlerror());
    return 1;
  }
  VkResult (*negotiate)(uint32_t*) = (VkResult(*)(uint32_t*))dlsym(lib, "vk_icdNegotiateLoaderICDInterfaceVersion");
  Gipa gipa = (Gipa)dlsym(lib, "vk_icdGetInstanceProcAddr");
  uint32_t ver = 5;
  if (negotiate) negotiate(&ver);
  VkInstance inst = NULL;
  if (!gipa) {
    printf("driver: FAIL no vk_icdGetInstanceProcAddr\n");
    return 1;
  }
  INST(vkCreateInstance);
  VkApplicationInfo app = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_1};
  VkInstanceCreateInfo ici = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app};
  STEP("vkCreateInstance", vkCreateInstance(&ici, NULL, &inst));
  INST(vkEnumeratePhysicalDevices);
  INST(vkCreateDevice);
  INST(vkGetDeviceProcAddr);
  uint32_t n = 1;
  VkPhysicalDevice phys;
  VkResult r = vkEnumeratePhysicalDevices(inst, &n, &phys);
  if ((r != VK_SUCCESS && r != VK_INCOMPLETE) || n == 0) {
    printf("driver: FAIL no GPU: %d\n", r);
    return 1;
  }
  const char* exts[] = {"VK_KHR_external_memory_fd", "VK_EXT_external_memory_dma_buf",
                        "VK_KHR_image_format_list", "VK_EXT_image_drm_format_modifier"};
  float prio = 1;
  VkDeviceQueueCreateInfo qci = {.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueCount = 1, .pQueuePriorities = &prio};
  VkDeviceCreateInfo dci = {.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qci,
                            .enabledExtensionCount = 4, .ppEnabledExtensionNames = exts};
  VkDevice dev;
  STEP("vkCreateDevice", vkCreateDevice(phys, &dci, NULL, &dev));
  DEV(vkCreateImage);
  DEV(vkGetImageMemoryRequirements);
  DEV(vkGetMemoryFdPropertiesKHR);
  DEV(vkAllocateMemory);
  DEV(vkBindImageMemory);
  DEV(vkGetDeviceQueue);
  DEV(vkCreateCommandPool);
  DEV(vkAllocateCommandBuffers);
  DEV(vkBeginCommandBuffer);
  DEV(vkCmdPipelineBarrier);
  DEV(vkCmdClearColorImage);
  DEV(vkEndCommandBuffer);
  DEV(vkQueueSubmit);
  DEV(vkQueueWaitIdle);

  VkSubresourceLayout plane = {.offset = 0, .rowPitch = pitch};
  VkImageDrmFormatModifierExplicitCreateInfoEXT mod = {
      .sType = VK_STRUCTURE_TYPE_IMAGE_DRM_FORMAT_MODIFIER_EXPLICIT_CREATE_INFO_EXT,
      .drmFormatModifier = 0 /* linear */, .drmFormatModifierPlaneCount = 1, .pPlaneLayouts = &plane};
  VkExternalMemoryImageCreateInfo ext = {.sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO, .pNext = &mod,
                                         .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT};
  VkImageCreateInfo im = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .pNext = &ext, .imageType = VK_IMAGE_TYPE_2D,
                          .format = VK_FORMAT_R8G8B8A8_UNORM, .extent = {w, h, 1}, .mipLevels = 1, .arrayLayers = 1,
                          .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT,
                          .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT};
  VkImage img;
  STEP("vkCreateImage", vkCreateImage(dev, &im, NULL, &img));
  VkMemoryRequirements req;
  vkGetImageMemoryRequirements(dev, img, &req);
  VkMemoryFdPropertiesKHR fp = {.sType = VK_STRUCTURE_TYPE_MEMORY_FD_PROPERTIES_KHR};
  STEP("vkGetMemoryFdPropertiesKHR",
       vkGetMemoryFdPropertiesKHR(dev, VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT, fd, &fp));
  uint32_t types = req.memoryTypeBits & fp.memoryTypeBits;
  if (!types) {
    printf("driver: FAIL no memory type (image %x, buffer %x)\n", req.memoryTypeBits, fp.memoryTypeBits);
    return 1;
  }
  VkMemoryDedicatedAllocateInfo ded = {.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, .image = img};
  VkImportMemoryFdInfoKHR imp = {.sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR, .pNext = &ded,
                                 .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT, .fd = fd};
  VkMemoryAllocateInfo mai = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = &imp, .allocationSize = req.size,
                              .memoryTypeIndex = (uint32_t)__builtin_ctz(types)};
  VkDeviceMemory mem;
  STEP("importing the buffer", vkAllocateMemory(dev, &mai, NULL, &mem));
  STEP("vkBindImageMemory", vkBindImageMemory(dev, img, mem, 0));
  VkQueue q;
  vkGetDeviceQueue(dev, 0, 0, &q);
  VkCommandPoolCreateInfo pci = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  VkCommandPool pool;
  STEP("vkCreateCommandPool", vkCreateCommandPool(dev, &pci, NULL, &pool));
  VkCommandBufferAllocateInfo cai = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool,
                                     .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1};
  VkCommandBuffer cb;
  STEP("vkAllocateCommandBuffers", vkAllocateCommandBuffers(dev, &cai, &cb));
  VkCommandBufferBeginInfo bi = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  STEP("vkBeginCommandBuffer", vkBeginCommandBuffer(cb, &bi));
  VkImageSubresourceRange all = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  VkImageMemoryBarrier b = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_GENERAL,
                            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                            .image = img, .subresourceRange = all};
  vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 1, &b);
  VkClearColorValue c = {.float32 = {51 / 255.f, 102 / 255.f, 153 / 255.f, 1}};
  vkCmdClearColorImage(cb, img, VK_IMAGE_LAYOUT_GENERAL, &c, 1, &all);
  b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
  b.dstAccessMask = 0;
  b.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
  b.srcQueueFamilyIndex = 0;
  b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_EXTERNAL;
  vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, NULL, 0, NULL, 1, &b);
  STEP("vkEndCommandBuffer", vkEndCommandBuffer(cb));
  VkSubmitInfo si = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb};
  STEP("vkQueueSubmit", vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE));
  STEP("drawing", vkQueueWaitIdle(q));
  printf("driver: ok\n");
  fflush(stdout);
  _Exit(0);  // the process is done with the driver
}
