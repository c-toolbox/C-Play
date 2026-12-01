/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CPLAY_VKINTEROP_H
#define CPLAY_VKINTEROP_H

// Vulkan -> OpenGL hand-off of the engine (engine DLL only, Vulkan/libplacebo FFmpeg tree).
//
// A ring of exportable images (Win32 NT handles) on the engine's Vulkan device. Each output
// frame of libplacebo (an AVVkFrame in video memory) is blitted, vertically flipped for
// OpenGL, into one of them on the GPU; OpenGL samples the imported image directly.
// Two exported binary semaphores per image order the accesses:
//   ready: signaled by the blit, waited for by OpenGL before reading;
//   done:  signaled by OpenGL when it stopped reading, waited for by the next blit.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
#include <libavutil/hwcontext_vulkan.h>
}
#include "../utils/ffmpegversioncheck.h" // headers of the Vulkan/libplacebo FFmpeg tree only

#include <cstdint>
#include <string>
#include <vector>

namespace cpvk {

// Index of the Vulkan physical device with this UUID in the loader's enumeration order (as
// FFmpeg enumerates them), or -1.
int findVulkanDeviceIndex(const uint8_t uuid[16]);

// The Vulkan device (AV_HWDEVICE_TYPE_VULKAN) can produce output frames in pixelFormat (enum
// cpvk_pixel_format): libplacebo renders it, and it can be blitted and downloaded.
bool outputFormatSupported(AVBufferRef *device, int pixelFormat);

class Interop {
public:
    struct Image {
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkDeviceSize size = 0;
        void *memoryHandle = nullptr;
        VkSemaphore ready = VK_NULL_HANDLE;
        VkSemaphore done = VK_NULL_HANDLE;
        void *readyHandle = nullptr;
        void *doneHandle = nullptr;
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        VkFence fence = VK_NULL_HANDLE;
        bool fencePending = false;
        bool used = false;          // written before: acquire from the external (OpenGL) owner
        AVFrame *source = nullptr;  // kept until the blit reading it finished
    };

    ~Interop();

    // Loads the device functions and checks the external memory/semaphore extensions.
    // uuid (all zero = no check) must match the Vulkan device for OpenGL to import.
    bool init(AVBufferRef *device, const uint8_t uuid[16], std::string &error);
    bool ready() const { return m_device != nullptr; }

    // count images of width x height in pixelFormat (enum cpvk_pixel_format).
    bool createImages(int count, int width, int height, int pixelFormat, std::string &error);
    void destroyImages();
    const std::vector<Image> &images() const { return m_images; }
    int width() const { return m_width; }
    int height() const { return m_height; }
    int pixelFormat() const { return m_pixelFormat; }

    // Blits frame (AV_PIX_FMT_VULKAN, same size) into image index. waitReady consumes a ready
    // signal OpenGL never waited for (frame dropped), waitDone the release by OpenGL.
    bool blit(int index, const AVFrame *frame, bool waitReady, bool waitDone, std::string &error);

private:
    bool loadFunctions(std::string &error);
    void destroyImage(Image &image);
    void waitImage(Image &image);
    // Frees the source frames of finished blits (no waiting).
    void reclaimSources();
    int memoryType(uint32_t bits, VkMemoryPropertyFlags flags) const;

    AVBufferRef *m_device = nullptr;
    AVHWDeviceContext *m_deviceCtx = nullptr;
    AVVulkanDeviceContext *m_vk = nullptr;
    VkDevice m_dev = VK_NULL_HANDLE;
    uint32_t m_queueFamily = 0;
    VkQueue m_queue = VK_NULL_HANDLE;
    VkCommandPool m_pool = VK_NULL_HANDLE;
    VkPhysicalDeviceMemoryProperties m_memProps{};

    std::vector<Image> m_images;
    int m_width = 0;
    int m_height = 0;
    int m_pixelFormat = 0;
    VkFormat m_format = VK_FORMAT_UNDEFINED;

    struct Fns {
        PFN_vkGetDeviceProcAddr getDeviceProcAddr = nullptr;
        PFN_vkGetPhysicalDeviceMemoryProperties getPhysicalDeviceMemoryProperties = nullptr;
        PFN_vkGetPhysicalDeviceProperties2 getPhysicalDeviceProperties2 = nullptr;
        PFN_vkGetPhysicalDeviceImageFormatProperties2 getPhysicalDeviceImageFormatProperties2 = nullptr;
        PFN_vkGetDeviceQueue getDeviceQueue = nullptr;
        PFN_vkCreateImage createImage = nullptr;
        PFN_vkDestroyImage destroyImage = nullptr;
        PFN_vkGetImageMemoryRequirements getImageMemoryRequirements = nullptr;
        PFN_vkAllocateMemory allocateMemory = nullptr;
        PFN_vkFreeMemory freeMemory = nullptr;
        PFN_vkBindImageMemory bindImageMemory = nullptr;
        PFN_vkGetMemoryWin32HandleKHR getMemoryWin32Handle = nullptr;
        PFN_vkCreateSemaphore createSemaphore = nullptr;
        PFN_vkDestroySemaphore destroySemaphore = nullptr;
        PFN_vkGetSemaphoreWin32HandleKHR getSemaphoreWin32Handle = nullptr;
        PFN_vkCreateCommandPool createCommandPool = nullptr;
        PFN_vkDestroyCommandPool destroyCommandPool = nullptr;
        PFN_vkAllocateCommandBuffers allocateCommandBuffers = nullptr;
        PFN_vkFreeCommandBuffers freeCommandBuffers = nullptr;
        PFN_vkBeginCommandBuffer beginCommandBuffer = nullptr;
        PFN_vkEndCommandBuffer endCommandBuffer = nullptr;
        PFN_vkCmdPipelineBarrier cmdPipelineBarrier = nullptr;
        PFN_vkCmdBlitImage cmdBlitImage = nullptr;
        PFN_vkQueueSubmit queueSubmit = nullptr;
        PFN_vkCreateFence createFence = nullptr;
        PFN_vkDestroyFence destroyFence = nullptr;
        PFN_vkWaitForFences waitForFences = nullptr;
        PFN_vkResetFences resetFences = nullptr;
        PFN_vkGetFenceStatus getFenceStatus = nullptr;
    } f;
};

} // namespace cpvk

#endif // CPLAY_VKINTEROP_H
