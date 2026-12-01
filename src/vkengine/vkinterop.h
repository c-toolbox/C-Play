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
// Images shared with OpenGL as Win32 NT handles, in one of two modes:
//   Direct: libplacebo's output frames themselves. FFmpeg allocates its Vulkan frames with
//           exportable memory, so each image of libplacebo's output pool is exported once, the
//           first time a frame uses it, and frames are handed over without a copy. libplacebo
//           renders them already flipped for OpenGL.
//   Copy:   a ring of images of our own, each frame blitted into one (the fallback when the
//           output frames cannot be exported).
// Two exported binary semaphores per image order the accesses:
//   ready: signaled by the hand-off (Direct) or the blit (Copy), waited for by OpenGL before reading;
//   done:  signaled by OpenGL when it stopped reading, waited for by the engine before the image
//          is written again.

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
    enum class Mode { Direct, Copy };

    struct Image {
        VkImage image = VK_NULL_HANDLE;         // Direct: owned by FFmpeg's frame pool
        VkDeviceMemory memory = VK_NULL_HANDLE; // Copy only (owned)
        VkDeviceSize size = 0;
        bool dedicated = true;
        void *memoryHandle = nullptr;
        VkSemaphore ready = VK_NULL_HANDLE;
        VkSemaphore done = VK_NULL_HANDLE;
        void *readyHandle = nullptr;
        void *doneHandle = nullptr;
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        VkFence fence = VK_NULL_HANDLE;
        bool fencePending = false;
        bool used = false;          // Copy: written before, acquire from the external (OpenGL) owner
        // Direct: the frame while it is shared with OpenGL (its image is out of FFmpeg's pool).
        // Copy: the blit source, kept until the blit finished.
        AVFrame *frame = nullptr;
        uint32_t queueFamily = VK_QUEUE_FAMILY_IGNORED; // Direct: the frame's own, restored on reclaim
    };

    enum class Lookup {
        Found,       // index is the frame's image
        NewPool,     // the frame is from another pool: start a new set of images with reset()
        Unsupported, // the frame cannot be shared as is: use Copy mode
        Error
    };

    ~Interop();

    // Loads the device functions and checks the external memory/semaphore extensions.
    // uuid (all zero = no check) must match the Vulkan device for OpenGL to import.
    bool init(AVBufferRef *device, const uint8_t uuid[16], std::string &error);
    bool ready() const { return m_device != nullptr; }

    // Drops the current images and starts a new set for width x height in pixelFormat (enum
    // cpvk_pixel_format). Copy mode creates its count images now; Direct mode registers the
    // images of the output pool as frames arrive (directImage()). Frames still shared are
    // dropped: OpenGL imports keep their own reference to the memory.
    bool reset(Mode mode, int count, int width, int height, int pixelFormat, std::string &error);
    void destroyImages();
    Mode mode() const { return m_mode; }
    const std::vector<Image> &images() const { return m_images; }
    int width() const { return m_width; }
    int height() const { return m_height; }
    int pixelFormat() const { return m_pixelFormat; }

    // Direct: the image of frame, exported and registered the first time it is seen.
    Lookup directImage(const AVFrame *frame, int &index, std::string &error);
    // Direct: hands frame (whose image is images()[index]) to OpenGL: released to the external
    // queue family in SHADER_READ_ONLY layout once libplacebo finished it, ready signaled. The
    // frame is held until reclaim().
    bool share(int index, const AVFrame *frame, std::string &error);
    // Direct: takes the image back once OpenGL signaled done (glUsed), or without OpenGL ever
    // having waited for ready (a dropped frame), and returns the frame to its pool.
    void reclaim(int index, bool glUsed);

    // Copy: blits frame (AV_PIX_FMT_VULKAN, same size, already flipped) into image index.
    // waitReady consumes a ready signal OpenGL never waited for (frame dropped), waitDone the
    // release by OpenGL.
    bool blit(int index, const AVFrame *frame, bool waitReady, bool waitDone, std::string &error);

private:
    bool loadFunctions(std::string &error);
    bool createCopyImages(int count, std::string &error);
    // Exported semaphores, command buffer and fence of an image.
    bool createSync(Image &image, std::string &error);
    void destroyImage(Image &image);
    void waitImage(Image &image);
    // Copy: frees the source frames of finished blits (no waiting).
    void reclaimSources();
    bool submit(Image &image, uint32_t waitCount, const VkSemaphore *waitSems, const uint64_t *waitValues,
                uint32_t signalCount, const VkSemaphore *signalSems, const uint64_t *signalValues, std::string &error);
    int memoryType(uint32_t bits, VkMemoryPropertyFlags flags) const;

    AVBufferRef *m_device = nullptr;
    AVHWDeviceContext *m_deviceCtx = nullptr;
    AVVulkanDeviceContext *m_vk = nullptr;
    VkDevice m_dev = VK_NULL_HANDLE;
    uint32_t m_queueFamily = 0;
    VkQueue m_queue = VK_NULL_HANDLE;
    VkCommandPool m_pool = VK_NULL_HANDLE;
    VkPhysicalDeviceMemoryProperties m_memProps{};

    Mode m_mode = Mode::Direct;
    AVBufferRef *m_framesRef = nullptr; // Direct: the output pool the images belong to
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
        PFN_vkCreateImage createImage = nullptr;
        PFN_vkDestroyImage destroyImage = nullptr;
        PFN_vkGetImageMemoryRequirements getImageMemoryRequirements = nullptr;
        PFN_vkGetImageMemoryRequirements2 getImageMemoryRequirements2 = nullptr;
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
