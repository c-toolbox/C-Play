/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "vkinterop.h"

#include "cplay_vkengine.h"

#include <windows.h>

#include <cstring>

namespace cpvk {

namespace {

bool hasExtension(const char *const *list, int count, const char *name) {
    for (int i = 0; i < count; ++i) {
        if (list[i] && std::strcmp(list[i], name) == 0)
            return true;
    }
    return false;
}

VkFormat vkFormatFor(int pixelFormat) {
    switch (pixelFormat) {
    case CPVK_FMT_RGBA16:
        return VK_FORMAT_R16G16B16A16_UNORM;
    case CPVK_FMT_RGBAF16:
        return VK_FORMAT_R16G16B16A16_SFLOAT;
    case CPVK_FMT_RGB10A2:
        // AV_PIX_FMT_X2BGR10LE in FFmpeg, GL_RGB10_A2 in OpenGL (EXT_external_objects).
        return VK_FORMAT_A2B10G10R10_UNORM_PACK32;
    default:
        return VK_FORMAT_R8G8B8A8_UNORM;
    }
}

bool uuidSet(const uint8_t uuid[16]) {
    for (int i = 0; i < 16; ++i) {
        if (uuid[i])
            return true;
    }
    return false;
}

} // namespace

bool outputFormatSupported(AVBufferRef *device, int pixelFormat) {
    if (!device)
        return false;
    const auto *ctx = reinterpret_cast<const AVHWDeviceContext *>(device->data);
    const auto *vk = static_cast<const AVVulkanDeviceContext *>(ctx->hwctx);
    auto getFormatProperties = reinterpret_cast<PFN_vkGetPhysicalDeviceFormatProperties>(
        vk->get_proc_addr(vk->inst, "vkGetPhysicalDeviceFormatProperties"));
    if (!getFormatProperties)
        return false;
    VkFormatProperties props{};
    getFormatProperties(vk->phys_dev, vkFormatFor(pixelFormat), &props);
    // FFmpeg allocates libplacebo's output frames as storage images; the interop blit reads them
    // and writes the exported images; libplacebo downloads host frames with transfers.
    constexpr VkFormatFeatureFlags needed = VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT
                                            | VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT
                                            | VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
    return (props.optimalTilingFeatures & needed) == needed;
}

int findVulkanDeviceIndex(const uint8_t uuid[16]) {
    if (!uuid || !uuidSet(uuid))
        return -1;
    HMODULE loader = LoadLibraryW(L"vulkan-1.dll");
    if (!loader)
        return -1;
    auto gipa = reinterpret_cast<PFN_vkGetInstanceProcAddr>(reinterpret_cast<void *>(GetProcAddress(loader, "vkGetInstanceProcAddr")));
    int found = -1;
    if (gipa) {
        auto createInstance = reinterpret_cast<PFN_vkCreateInstance>(gipa(nullptr, "vkCreateInstance"));
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.pApplicationName = "C-Play device query";
        app.apiVersion = VK_API_VERSION_1_1;
        VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        ci.pApplicationInfo = &app;
        VkInstance instance = VK_NULL_HANDLE;
        if (createInstance && createInstance(&ci, nullptr, &instance) == VK_SUCCESS) {
            auto enumerate = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(gipa(instance, "vkEnumeratePhysicalDevices"));
            auto props2 = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties2>(gipa(instance, "vkGetPhysicalDeviceProperties2"));
            auto destroy = reinterpret_cast<PFN_vkDestroyInstance>(gipa(instance, "vkDestroyInstance"));
            uint32_t count = 0;
            if (enumerate && props2 && enumerate(instance, &count, nullptr) == VK_SUCCESS && count > 0) {
                std::vector<VkPhysicalDevice> devices(count);
                enumerate(instance, &count, devices.data());
                for (uint32_t i = 0; i < count && found < 0; ++i) {
                    VkPhysicalDeviceIDProperties id{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES};
                    VkPhysicalDeviceProperties2 p{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
                    p.pNext = &id;
                    props2(devices[i], &p);
                    if (std::memcmp(id.deviceUUID, uuid, VK_UUID_SIZE) == 0)
                        found = static_cast<int>(i);
                }
            }
            if (destroy)
                destroy(instance, nullptr);
        }
    }
    FreeLibrary(loader);
    return found;
}

Interop::~Interop() {
    destroyImages();
    if (m_pool && f.destroyCommandPool)
        f.destroyCommandPool(m_dev, m_pool, nullptr);
    av_buffer_unref(&m_device);
}

bool Interop::loadFunctions(std::string &error) {
    auto gipa = m_vk->get_proc_addr;
    VkInstance inst = m_vk->inst;
    f.getDeviceProcAddr = reinterpret_cast<PFN_vkGetDeviceProcAddr>(gipa(inst, "vkGetDeviceProcAddr"));
    f.getPhysicalDeviceMemoryProperties = reinterpret_cast<PFN_vkGetPhysicalDeviceMemoryProperties>(gipa(inst, "vkGetPhysicalDeviceMemoryProperties"));
    f.getPhysicalDeviceProperties2 = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties2>(gipa(inst, "vkGetPhysicalDeviceProperties2"));
    f.getPhysicalDeviceImageFormatProperties2 = reinterpret_cast<PFN_vkGetPhysicalDeviceImageFormatProperties2>(gipa(inst, "vkGetPhysicalDeviceImageFormatProperties2"));
    if (!f.getDeviceProcAddr || !f.getPhysicalDeviceMemoryProperties || !f.getPhysicalDeviceProperties2
        || !f.getPhysicalDeviceImageFormatProperties2) {
        error = "missing Vulkan instance functions";
        return false;
    }
    bool ok = true;
    auto load = [&](auto &fn, const char *name) {
        fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(f.getDeviceProcAddr(m_dev, name));
        if (!fn) {
            error = std::string("missing Vulkan function ") + name;
            ok = false;
        }
    };
    PFN_vkGetDeviceQueue2 getDeviceQueue2 = nullptr;
    load(getDeviceQueue2, "vkGetDeviceQueue2");
    load(f.createImage, "vkCreateImage");
    load(f.destroyImage, "vkDestroyImage");
    load(f.getImageMemoryRequirements, "vkGetImageMemoryRequirements");
    load(f.allocateMemory, "vkAllocateMemory");
    load(f.freeMemory, "vkFreeMemory");
    load(f.bindImageMemory, "vkBindImageMemory");
    load(f.getMemoryWin32Handle, "vkGetMemoryWin32HandleKHR");
    load(f.createSemaphore, "vkCreateSemaphore");
    load(f.destroySemaphore, "vkDestroySemaphore");
    load(f.getSemaphoreWin32Handle, "vkGetSemaphoreWin32HandleKHR");
    load(f.createCommandPool, "vkCreateCommandPool");
    load(f.destroyCommandPool, "vkDestroyCommandPool");
    load(f.allocateCommandBuffers, "vkAllocateCommandBuffers");
    load(f.freeCommandBuffers, "vkFreeCommandBuffers");
    load(f.beginCommandBuffer, "vkBeginCommandBuffer");
    load(f.endCommandBuffer, "vkEndCommandBuffer");
    load(f.cmdPipelineBarrier, "vkCmdPipelineBarrier");
    load(f.cmdBlitImage, "vkCmdBlitImage");
    load(f.queueSubmit, "vkQueueSubmit");
    load(f.createFence, "vkCreateFence");
    load(f.destroyFence, "vkDestroyFence");
    load(f.waitForFences, "vkWaitForFences");
    load(f.resetFences, "vkResetFences");
    load(f.getFenceStatus, "vkGetFenceStatus");
    if (!ok)
        return false;

    // A graphics queue: vkCmdBlitImage needs one.
    int family = -1;
    for (int i = 0; i < m_vk->nb_qf; ++i) {
        if (m_vk->qf[i].flags & VK_QUEUE_GRAPHICS_BIT) {
            family = m_vk->qf[i].idx;
            break;
        }
    }
    if (family < 0) {
        error = "the Vulkan device has no graphics queue";
        return false;
    }
    m_queueFamily = static_cast<uint32_t>(family);
    VkDeviceQueueInfo2 qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_INFO_2};
    qi.flags = m_vk->queue_flags;
    qi.queueFamilyIndex = m_queueFamily;
    qi.queueIndex = 0;
    getDeviceQueue2(m_dev, &qi, &m_queue);
    if (!m_queue) {
        error = "could not get the graphics queue";
        return false;
    }
    return true;
}

bool Interop::init(AVBufferRef *device, const uint8_t uuid[16], std::string &error) {
    m_deviceCtx = reinterpret_cast<AVHWDeviceContext *>(device->data);
    m_vk = static_cast<AVVulkanDeviceContext *>(m_deviceCtx->hwctx);
    m_dev = m_vk->act_dev;

    for (const char *ext : {VK_KHR_EXTERNAL_MEMORY_WIN32_EXTENSION_NAME, VK_KHR_EXTERNAL_SEMAPHORE_WIN32_EXTENSION_NAME}) {
        if (!hasExtension(m_vk->enabled_dev_extensions, m_vk->nb_enabled_dev_extensions, ext)) {
            error = std::string("the Vulkan device was created without ") + ext;
            return false;
        }
    }
    if (!loadFunctions(error))
        return false;

    VkPhysicalDeviceIDProperties id{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES};
    VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    props.pNext = &id;
    f.getPhysicalDeviceProperties2(m_vk->phys_dev, &props);
    if (uuid && uuidSet(uuid) && std::memcmp(id.deviceUUID, uuid, VK_UUID_SIZE) != 0) {
        error = std::string("the Vulkan device (") + props.properties.deviceName
                + ") is not the OpenGL device: set vulkan_device to the GPU that renders C-Play";
        return false;
    }
    f.getPhysicalDeviceMemoryProperties(m_vk->phys_dev, &m_memProps);

    VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pci.queueFamilyIndex = m_queueFamily;
    if (f.createCommandPool(m_dev, &pci, nullptr, &m_pool) != VK_SUCCESS) {
        error = "could not create a command pool";
        return false;
    }
    m_device = av_buffer_ref(device);
    return true;
}

int Interop::memoryType(uint32_t bits, VkMemoryPropertyFlags flags) const {
    for (uint32_t i = 0; i < m_memProps.memoryTypeCount; ++i) {
        if ((bits & (1u << i)) && (m_memProps.memoryTypes[i].propertyFlags & flags) == flags)
            return static_cast<int>(i);
    }
    return -1;
}

bool Interop::createImages(int count, int width, int height, int pixelFormat, std::string &error) {
    destroyImages();
    m_format = vkFormatFor(pixelFormat);

    // The format must be exportable as an optimally tiled, sampled transfer target.
    VkPhysicalDeviceExternalImageFormatInfo extFmt{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO};
    extFmt.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_BIT;
    VkPhysicalDeviceImageFormatInfo2 fmtInfo{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2};
    fmtInfo.pNext = &extFmt;
    fmtInfo.format = m_format;
    fmtInfo.type = VK_IMAGE_TYPE_2D;
    fmtInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    fmtInfo.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    VkExternalImageFormatProperties extProps{VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES};
    VkImageFormatProperties2 fmtProps{VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2};
    fmtProps.pNext = &extProps;
    if (f.getPhysicalDeviceImageFormatProperties2(m_vk->phys_dev, &fmtInfo, &fmtProps) != VK_SUCCESS
        || !(extProps.externalMemoryProperties.externalMemoryFeatures & VK_EXTERNAL_MEMORY_FEATURE_EXPORTABLE_BIT)) {
        error = "the output format cannot be exported as Win32 memory";
        return false;
    }

    m_images.resize(static_cast<size_t>(count));
    for (Image &im : m_images) {
        VkExternalMemoryImageCreateInfo extInfo{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO};
        extInfo.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_BIT;
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.pNext = &extInfo;
        ci.imageType = VK_IMAGE_TYPE_2D;
        ci.format = m_format;
        ci.extent = {static_cast<uint32_t>(width), static_cast<uint32_t>(height), 1};
        ci.mipLevels = 1;
        ci.arrayLayers = 1;
        ci.samples = VK_SAMPLE_COUNT_1_BIT;
        ci.tiling = VK_IMAGE_TILING_OPTIMAL;
        ci.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (f.createImage(m_dev, &ci, nullptr, &im.image) != VK_SUCCESS) {
            error = "could not create an exportable image";
            destroyImages();
            return false;
        }
        VkMemoryRequirements req{};
        f.getImageMemoryRequirements(m_dev, im.image, &req);
        const int type = memoryType(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        VkMemoryDedicatedAllocateInfo dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO};
        dedicated.image = im.image;
        VkExportMemoryAllocateInfo exportInfo{VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO};
        exportInfo.pNext = &dedicated;
        exportInfo.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_BIT;
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.pNext = &exportInfo;
        ai.allocationSize = req.size;
        ai.memoryTypeIndex = static_cast<uint32_t>(type);
        if (type < 0 || f.allocateMemory(m_dev, &ai, nullptr, &im.memory) != VK_SUCCESS
            || f.bindImageMemory(m_dev, im.image, im.memory, 0) != VK_SUCCESS) {
            error = "could not allocate exportable video memory";
            destroyImages();
            return false;
        }
        im.size = req.size;
        VkMemoryGetWin32HandleInfoKHR mh{VK_STRUCTURE_TYPE_MEMORY_GET_WIN32_HANDLE_INFO_KHR};
        mh.memory = im.memory;
        mh.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_BIT;
        HANDLE memHandle = nullptr;
        if (f.getMemoryWin32Handle(m_dev, &mh, &memHandle) != VK_SUCCESS) {
            error = "could not export the image memory";
            destroyImages();
            return false;
        }
        im.memoryHandle = memHandle;

        for (int s = 0; s < 2; ++s) {
            VkExportSemaphoreCreateInfo es{VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO};
            es.handleTypes = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_WIN32_BIT;
            VkSemaphoreCreateInfo sci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
            sci.pNext = &es;
            VkSemaphore &sem = s == 0 ? im.ready : im.done;
            HANDLE semHandle = nullptr;
            VkSemaphoreGetWin32HandleInfoKHR sh{VK_STRUCTURE_TYPE_SEMAPHORE_GET_WIN32_HANDLE_INFO_KHR};
            if (f.createSemaphore(m_dev, &sci, nullptr, &sem) == VK_SUCCESS) {
                sh.semaphore = sem;
                sh.handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_WIN32_BIT;
            }
            if (!sem || f.getSemaphoreWin32Handle(m_dev, &sh, &semHandle) != VK_SUCCESS) {
                error = "could not create exportable semaphores";
                destroyImages();
                return false;
            }
            (s == 0 ? im.readyHandle : im.doneHandle) = semHandle;
        }

        VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        cai.commandPool = m_pool;
        cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cai.commandBufferCount = 1;
        VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        if (f.allocateCommandBuffers(m_dev, &cai, &im.cmd) != VK_SUCCESS
            || f.createFence(m_dev, &fci, nullptr, &im.fence) != VK_SUCCESS) {
            error = "could not create command buffers";
            destroyImages();
            return false;
        }
    }
    m_width = width;
    m_height = height;
    m_pixelFormat = pixelFormat;
    return true;
}

void Interop::waitImage(Image &im) {
    if (im.fencePending) {
        f.waitForFences(m_dev, 1, &im.fence, VK_TRUE, UINT64_MAX);
        f.resetFences(m_dev, 1, &im.fence);
        im.fencePending = false;
    }
    av_frame_free(&im.source);
}

// A source frame only has to outlive its blit. Held until the image is blitted again, every
// image would keep one of libplacebo's output frames (and its pool would grow by as many).
void Interop::reclaimSources() {
    for (Image &im : m_images) {
        if (im.fencePending && f.getFenceStatus(m_dev, im.fence) == VK_SUCCESS)
            waitImage(im);
    }
}

void Interop::destroyImage(Image &im) {
    waitImage(im);
    if (im.fence)
        f.destroyFence(m_dev, im.fence, nullptr);
    if (im.cmd)
        f.freeCommandBuffers(m_dev, m_pool, 1, &im.cmd);
    if (im.ready)
        f.destroySemaphore(m_dev, im.ready, nullptr);
    if (im.done)
        f.destroySemaphore(m_dev, im.done, nullptr);
    for (void *h : {im.memoryHandle, im.readyHandle, im.doneHandle}) {
        if (h)
            CloseHandle(static_cast<HANDLE>(h));
    }
    if (im.image)
        f.destroyImage(m_dev, im.image, nullptr);
    // An OpenGL import keeps its own reference to the payload.
    if (im.memory)
        f.freeMemory(m_dev, im.memory, nullptr);
    im = Image{};
}

void Interop::destroyImages() {
    for (Image &im : m_images)
        destroyImage(im);
    m_images.clear();
    m_width = m_height = 0;
}

bool Interop::blit(int index, const AVFrame *frame, bool waitReady, bool waitDone, std::string &error) {
    if (index < 0 || index >= static_cast<int>(m_images.size()) || frame->format != AV_PIX_FMT_VULKAN
        || !frame->hw_frames_ctx) {
        error = "interop: not a Vulkan frame";
        return false;
    }
    reclaimSources();
    Image &im = m_images[static_cast<size_t>(index)];
    waitImage(im);

    auto *hwfc = reinterpret_cast<AVHWFramesContext *>(frame->hw_frames_ctx->data);
    auto *vkfc = static_cast<AVVulkanFramesContext *>(hwfc->hwctx);
    auto *vkf = reinterpret_cast<AVVkFrame *>(frame->data[0]);
    const int32_t w = frame->width;
    const int32_t h = frame->height;

    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    f.beginCommandBuffer(im.cmd, &bi);

    const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkfc->lock_frame(hwfc, vkf);

    VkImageMemoryBarrier pre[2]{};
    pre[0].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    pre[0].srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    pre[0].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    pre[0].oldLayout = vkf->layout[0];
    pre[0].newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    pre[0].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    pre[0].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    pre[0].image = vkf->img[0];
    pre[0].subresourceRange = range;
    // The previous content is overwritten: acquire from OpenGL without keeping it.
    pre[1].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    pre[1].srcAccessMask = 0;
    pre[1].dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    pre[1].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    pre[1].newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    pre[1].srcQueueFamilyIndex = im.used ? VK_QUEUE_FAMILY_EXTERNAL : VK_QUEUE_FAMILY_IGNORED;
    pre[1].dstQueueFamilyIndex = im.used ? m_queueFamily : VK_QUEUE_FAMILY_IGNORED;
    pre[1].image = im.image;
    pre[1].subresourceRange = range;
    f.cmdPipelineBarrier(im.cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr,
                         0, nullptr, 2, pre);

    // Vertical flip: OpenGL textures start with the bottom row, like mpv's flipped rendering.
    VkImageBlit region{};
    region.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.srcOffsets[0] = {0, 0, 0};
    region.srcOffsets[1] = {w, h, 1};
    region.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.dstOffsets[0] = {0, h, 0};
    region.dstOffsets[1] = {w, 0, 1};
    f.cmdBlitImage(im.cmd, vkf->img[0], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, im.image,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region, VK_FILTER_NEAREST);

    // Release to OpenGL (external queue family) for sampling.
    VkImageMemoryBarrier post{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    post.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    post.dstAccessMask = 0;
    post.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    post.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    post.srcQueueFamilyIndex = m_queueFamily;
    post.dstQueueFamilyIndex = VK_QUEUE_FAMILY_EXTERNAL;
    post.image = im.image;
    post.subresourceRange = range;
    f.cmdPipelineBarrier(im.cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, 0, 0, nullptr,
                         0, nullptr, 1, &post);
    f.endCommandBuffer(im.cmd);

    // Waits: the frame's timeline (libplacebo finished it), OpenGL's release of the image, and
    // a ready signal of a dropped frame OpenGL never consumed (binary semaphores must alternate).
    VkSemaphore waitSems[3];
    uint64_t waitValues[3];
    VkPipelineStageFlags waitStages[3];
    uint32_t waitCount = 0;
    waitSems[waitCount] = vkf->sem[0];
    waitValues[waitCount] = vkf->sem_value[0];
    waitStages[waitCount++] = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    if (waitDone) {
        waitSems[waitCount] = im.done;
        waitValues[waitCount] = 0;
        waitStages[waitCount++] = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    }
    if (waitReady) {
        waitSems[waitCount] = im.ready;
        waitValues[waitCount] = 0;
        waitStages[waitCount++] = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    }
    VkSemaphore signalSems[2] = {vkf->sem[0], im.ready};
    uint64_t signalValues[2] = {vkf->sem_value[0] + 1, 0};

    VkTimelineSemaphoreSubmitInfo tsi{VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO};
    tsi.waitSemaphoreValueCount = waitCount;
    tsi.pWaitSemaphoreValues = waitValues;
    tsi.signalSemaphoreValueCount = 2;
    tsi.pSignalSemaphoreValues = signalValues;
    VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.pNext = &tsi;
    si.waitSemaphoreCount = waitCount;
    si.pWaitSemaphores = waitSems;
    si.pWaitDstStageMask = waitStages;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &im.cmd;
    si.signalSemaphoreCount = 2;
    si.pSignalSemaphores = signalSems;

    if (m_vk->lock_queue)
        m_vk->lock_queue(m_deviceCtx, m_queueFamily, 0);
    const VkResult result = f.queueSubmit(m_queue, 1, &si, im.fence);
    if (m_vk->unlock_queue)
        m_vk->unlock_queue(m_deviceCtx, m_queueFamily, 0);

    if (result == VK_SUCCESS) {
        vkf->sem_value[0]++;
        vkf->layout[0] = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        vkf->access[0] = VK_ACCESS_2_TRANSFER_READ_BIT;
    }
    vkfc->unlock_frame(hwfc, vkf);
    if (result != VK_SUCCESS) {
        error = "interop: vkQueueSubmit failed (" + std::to_string(static_cast<int>(result)) + ")";
        return false;
    }
    im.fencePending = true;
    im.used = true;
    im.source = av_frame_clone(frame); // the source image must outlive the blit
    return true;
}

} // namespace cpvk
