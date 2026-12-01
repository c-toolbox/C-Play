/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CPLAY_GLINTEROP_H
#define CPLAY_GLINTEROP_H

// OpenGL side of the Vulkan engine hand-off: GL_EXT_memory_object(_win32) and
// GL_EXT_semaphore(_win32), loaded at runtime (the GL loader of C-Play does not cover them).
// Header only, no OpenGL header needed: used by C-Play and by cplay_vkengine_test.

#include <cstdint>
#include <type_traits>

#ifdef _WIN32
#define CPLAY_GLI_APIENTRY __stdcall
#else
#define CPLAY_GLI_APIENTRY
#endif

namespace cplay::glinterop {

constexpr unsigned int TEXTURE_TILING = 0x9580;            // GL_TEXTURE_TILING_EXT
constexpr unsigned int DEDICATED_MEMORY_OBJECT = 0x9581;   // GL_DEDICATED_MEMORY_OBJECT_EXT
constexpr unsigned int OPTIMAL_TILING = 0x9584;            // GL_OPTIMAL_TILING_EXT
constexpr unsigned int HANDLE_TYPE_OPAQUE_WIN32 = 0x9587;  // GL_HANDLE_TYPE_OPAQUE_WIN32_EXT
constexpr unsigned int LAYOUT_SHADER_READ_ONLY = 0x9591;   // GL_LAYOUT_SHADER_READ_ONLY_EXT
constexpr unsigned int NUM_DEVICE_UUIDS = 0x9596;          // GL_NUM_DEVICE_UUIDS_EXT
constexpr unsigned int DEVICE_UUID = 0x9597;               // GL_DEVICE_UUID_EXT
constexpr unsigned int TEXTURE_2D = 0x0DE1;

struct Functions {
    void(CPLAY_GLI_APIENTRY *createMemoryObjects)(int n, unsigned int *memoryObjects) = nullptr;
    void(CPLAY_GLI_APIENTRY *deleteMemoryObjects)(int n, const unsigned int *memoryObjects) = nullptr;
    void(CPLAY_GLI_APIENTRY *memoryObjectParameteriv)(unsigned int memoryObject, unsigned int pname, const int *params) = nullptr;
    void(CPLAY_GLI_APIENTRY *importMemoryWin32Handle)(unsigned int memory, uint64_t size, unsigned int handleType, void *handle) = nullptr;
    void(CPLAY_GLI_APIENTRY *texStorageMem2D)(unsigned int target, int levels, unsigned int internalFormat, int width,
                                              int height, unsigned int memory, uint64_t offset) = nullptr;
    void(CPLAY_GLI_APIENTRY *genSemaphores)(int n, unsigned int *semaphores) = nullptr;
    void(CPLAY_GLI_APIENTRY *deleteSemaphores)(int n, const unsigned int *semaphores) = nullptr;
    void(CPLAY_GLI_APIENTRY *importSemaphoreWin32Handle)(unsigned int semaphore, unsigned int handleType, void *handle) = nullptr;
    void(CPLAY_GLI_APIENTRY *waitSemaphore)(unsigned int semaphore, unsigned int numBufferBarriers, const unsigned int *buffers,
                                            unsigned int numTextureBarriers, const unsigned int *textures,
                                            const unsigned int *srcLayouts) = nullptr;
    void(CPLAY_GLI_APIENTRY *signalSemaphore)(unsigned int semaphore, unsigned int numBufferBarriers, const unsigned int *buffers,
                                              unsigned int numTextureBarriers, const unsigned int *textures,
                                              const unsigned int *dstLayouts) = nullptr;
    void(CPLAY_GLI_APIENTRY *getUnsignedBytei_v)(unsigned int target, unsigned int index, unsigned char *data) = nullptr;
    void(CPLAY_GLI_APIENTRY *getIntegerv)(unsigned int pname, int *data) = nullptr;

    // getProc(name) returns the function address of the current context, or null.
    template <typename GetProc>
    bool load(GetProc getProc) {
        auto get = [&](auto &fn, const char *name) {
            fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(getProc(name));
            return fn != nullptr;
        };
        bool ok = true;
        ok = get(createMemoryObjects, "glCreateMemoryObjectsEXT") && ok;
        ok = get(deleteMemoryObjects, "glDeleteMemoryObjectsEXT") && ok;
        ok = get(memoryObjectParameteriv, "glMemoryObjectParameterivEXT") && ok;
        ok = get(importMemoryWin32Handle, "glImportMemoryWin32HandleEXT") && ok;
        ok = get(texStorageMem2D, "glTexStorageMem2DEXT") && ok;
        ok = get(genSemaphores, "glGenSemaphoresEXT") && ok;
        ok = get(deleteSemaphores, "glDeleteSemaphoresEXT") && ok;
        ok = get(importSemaphoreWin32Handle, "glImportSemaphoreWin32HandleEXT") && ok;
        ok = get(waitSemaphore, "glWaitSemaphoreEXT") && ok;
        ok = get(signalSemaphore, "glSignalSemaphoreEXT") && ok;
        ok = get(getUnsignedBytei_v, "glGetUnsignedBytei_vEXT") && ok;
        if (!getIntegerv)
            get(getIntegerv, "glGetIntegerv");
        return ok;
    }

    // UUID of the device running this context (all zero when unknown).
    bool deviceUuid(uint8_t uuid[16]) const {
        for (int i = 0; i < 16; ++i)
            uuid[i] = 0;
        if (!getUnsignedBytei_v || !getIntegerv)
            return false;
        int count = 0;
        getIntegerv(NUM_DEVICE_UUIDS, &count);
        if (count < 1)
            return false;
        getUnsignedBytei_v(DEVICE_UUID, 0, uuid);
        return true;
    }
};

} // namespace cplay::glinterop

#endif // CPLAY_GLINTEROP_H
