/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

// Console test of cplay_vkengine: plays a file against a simulated 60 Hz render loop and checks
// the clock, pause, seek and loop behaviour.
//   cplay_vkengine_test <file> [seconds] [rgba8|rgba16|rgbaf16|rgb10a2] [maxW maxH]

#include "cplay_vkengine.h"
#include "glinterop.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <GL/gl.h>
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

namespace {

void CPVK_CALL logCallback(void *, int level, const char *message) {
    static const char *names[] = {"error", "warning", "info", "debug"};
    std::printf("  [%s] %s\n", names[level < 0 || level > 3 ? 3 : level], message);
}

cpvk_status status(cpvk_player *p) {
    cpvk_status s{};
    s.struct_size = sizeof(s);
    cpvk_get_status(p, &s);
    return s;
}

int failures = 0;
void check(bool ok, const char *what) {
    std::printf("%s %s\n", ok ? "  PASS" : "  FAIL", what);
    if (!ok)
        ++failures;
}

struct RunStats {
    int frames = 0;
    double firstPts = -1.0;
    double lastPts = -1.0;
    int backwards = 0;
};

// Simulated render loop: acquire, "upload" (touch the memory), release.
RunStats renderFor(cpvk_player *p, double seconds) {
    RunStats stats;
    const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
    volatile uint8_t sink = 0;
    while (std::chrono::steady_clock::now() < end) {
        cpvk_frame f{};
        if (cpvk_acquire_frame(p, &f)) {
            const auto *bytes = static_cast<const uint8_t *>(f.data);
            for (size_t i = 0; i < static_cast<size_t>(f.stride) * f.height; i += 4096)
                sink = sink + bytes[i];
            if (stats.firstPts < 0) {
                stats.firstPts = f.pts;
                if (f.pixel_format == CPVK_FMT_RGB10A2) {
                    // The padding bits are opaque alpha (frames copied with glCopyImageSubData keep them).
                    size_t transparent = 0;
                    for (int y = 0; y < f.height; y += 7) {
                        const uint8_t *row = bytes + static_cast<size_t>(y) * f.stride;
                        for (int x = 0; x < f.width; x += 7)
                            transparent += (row[x * 4 + 3] >> 6) != 3 ? 1 : 0;
                    }
                    check(transparent == 0, "rgb10a2 host frame alpha bits are opaque");
                }
                // CPVK_DUMP=<file.ppm>: the first frame as a top-down 8-bit PPM (orientation/colour check).
                static bool dumped = false;
                const char *dump = std::getenv("CPVK_DUMP");
                if (dump && !dumped && f.pixel_format != CPVK_FMT_RGBAF16) {
                    dumped = true;
                    if (FILE *file = std::fopen(dump, "wb")) {
                        std::fprintf(file, "P6\n%d %d\n255\n", f.width, f.height);
                        const bool wide = f.pixel_format == CPVK_FMT_RGBA16;
                        const bool packed10 = f.pixel_format == CPVK_FMT_RGB10A2;
                        for (int y = f.height - 1; y >= 0; --y) {
                            const uint8_t *row = bytes + static_cast<size_t>(y) * f.stride;
                            for (int x = 0; x < f.width; ++x) {
                                uint32_t px = 0;
                                if (packed10)
                                    std::memcpy(&px, row + x * 4, 4);
                                for (int c = 0; c < 3; ++c)
                                    std::fputc(packed10 ? static_cast<int>((px >> (c * 10 + 2)) & 0xFF)
                                               : wide   ? row[x * 8 + c * 2 + 1]
                                                        : row[x * 4 + c],
                                               file);
                            }
                        }
                        std::fclose(file);
                    }
                }
            }
            if (stats.lastPts >= 0 && f.pts < stats.lastPts)
                ++stats.backwards;
            stats.lastPts = f.pts;
            ++stats.frames;
            cpvk_release_frame(p, f.slot);
        }
        std::this_thread::sleep_for(std::chrono::microseconds(16667));
    }
    return stats;
}

bool waitOpened(cpvk_player *p, double timeout) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(timeout);
    while (std::chrono::steady_clock::now() < end) {
        const cpvk_status s = status(p);
        if (s.failed) {
            std::printf("FAILED: %s\n", s.error);
            return false;
        }
        if (s.opened)
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    std::printf("FAILED: timeout opening\n");
    return false;
}

#ifdef _WIN32
// CPVK_GLTEST=1: the OpenGL interop path, as C-Play uses it, in a hidden WGL context.
int runGlInteropTest(const char *path, double seconds, int pixelFormat) {
    WNDCLASSA wc{};
    wc.lpfnWndProc = DefWindowProcA;
    wc.hInstance = GetModuleHandleA(nullptr);
    wc.lpszClassName = "cpvk_gltest";
    RegisterClassA(&wc);
    HWND hwnd = CreateWindowA("cpvk_gltest", "cpvk", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr, nullptr, wc.hInstance, nullptr);
    HDC dc = GetDC(hwnd);
    PIXELFORMATDESCRIPTOR pfd{sizeof(pfd), 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER, PFD_TYPE_RGBA, 32};
    SetPixelFormat(dc, ChoosePixelFormat(dc, &pfd), &pfd);
    HGLRC rc = wglCreateContext(dc);
    wglMakeCurrent(dc, rc);
    std::printf("OpenGL: %s / %s\n", reinterpret_cast<const char *>(glGetString(GL_RENDERER)),
                reinterpret_cast<const char *>(glGetString(GL_VERSION)));

    cplay::glinterop::Functions gl;
    gl.getIntegerv = reinterpret_cast<decltype(gl.getIntegerv)>(&glGetIntegerv);
    if (!gl.load([](const char *name) { return reinterpret_cast<void *>(wglGetProcAddress(name)); })) {
        std::printf("FAILED: no GL_EXT_memory_object_win32 / GL_EXT_semaphore_win32\n");
        return 1;
    }
    cpvk_config config{};
    config.struct_size = sizeof(config);
    config.hw_decode = 1;
    config.queue_frames = 4;
    config.gpu_interop = 1;
    config.pixel_format = pixelFormat;
    gl.deviceUuid(config.device_uuid);

    cpvk_player *p = cpvk_create(&config);
    cpvk_open(p, path);
    // Dimensions are known before shader compilation and the first decoded frame.
    // Start the paused playback check only once a frame is available.
    if (!waitOpened(p, 20.0)) {
        cpvk_destroy(p);
        return 1;
    }
    cpvk_status s = status(p);
    check(s.interop == 1, "engine uses OpenGL interop");
    if (!s.interop) {
        cpvk_destroy(p);
        return 1;
    }

    struct Imported {
        GLuint tex = 0;
        unsigned int memory = 0;
        unsigned int ready = 0;
        unsigned int done = 0;
    };
    std::vector<Imported> imported;
    uint32_t generation = 0;
    int w = 0, h = 0, format = 0;
    int front = -1;          // image shown now
    int frontSlot = -1;      // its engine id
    int generations = 0;
    GLenum glError = GL_NO_ERROR;
    auto dropImported = [&]() {
        for (Imported &im : imported) {
            glDeleteTextures(1, &im.tex);
            gl.deleteMemoryObjects(1, &im.memory);
            gl.deleteSemaphores(1, &im.ready);
            gl.deleteSemaphores(1, &im.done);
        }
        imported.clear();
    };
    // Imports the images the engine added since the last call (all of a new generation), as
    // C-Play does when a frame names an image it has not imported yet.
    auto importNew = [&]() {
        cpvk_interop_image images[32];
        uint32_t gen = 0;
        const int count = cpvk_get_interop_images(p, &gen, &w, &h, &format, images, 32);
        if (gen != generation) {
            dropImported(); // frames of the old images are gone (their releases are ignored)
            front = frontSlot = -1;
            generation = gen;
            ++generations;
        }
        const GLenum internalFormat = format == CPVK_FMT_RGBA8     ? 0x8058 /*GL_RGBA8*/
                                      : format == CPVK_FMT_RGBAF16 ? 0x881A /*GL_RGBA16F*/
                                      : format == CPVK_FMT_RGB10A2 ? 0x8059 /*GL_RGB10_A2*/
                                                                   : 0x805B /*GL_RGBA16*/;
        for (int i = static_cast<int>(imported.size()); i < count; ++i) {
            Imported &im = imported.emplace_back();
            gl.createMemoryObjects(1, &im.memory);
            const int dedicated = images[i].dedicated;
            gl.memoryObjectParameteriv(im.memory, cplay::glinterop::DEDICATED_MEMORY_OBJECT, &dedicated);
            gl.importMemoryWin32Handle(im.memory, images[i].memory_size, cplay::glinterop::HANDLE_TYPE_OPAQUE_WIN32,
                                       images[i].memory_handle);
            glGenTextures(1, &im.tex);
            glBindTexture(GL_TEXTURE_2D, im.tex);
            glTexParameteri(GL_TEXTURE_2D, cplay::glinterop::TEXTURE_TILING, cplay::glinterop::OPTIMAL_TILING);
            gl.texStorageMem2D(GL_TEXTURE_2D, 1, internalFormat, w, h, im.memory, 0);
            gl.genSemaphores(1, &im.ready);
            gl.importSemaphoreWin32Handle(im.ready, cplay::glinterop::HANDLE_TYPE_OPAQUE_WIN32, images[i].ready_semaphore);
            gl.genSemaphores(1, &im.done);
            gl.importSemaphoreWin32Handle(im.done, cplay::glinterop::HANDLE_TYPE_OPAQUE_WIN32, images[i].done_semaphore);
            std::printf("  imported image %d: %dx%d format %d, %llu bytes, dedicated %d (generation %u)\n", i, w, h,
                        format, static_cast<unsigned long long>(images[i].memory_size), images[i].dedicated, gen);
        }
        const GLenum e = glGetError();
        if (e != GL_NO_ERROR && glError == GL_NO_ERROR)
            glError = e;
    };

    const unsigned int layout = cplay::glinterop::LAYOUT_SHADER_READ_ONLY;
    int frames = 0;
    bool readBack = false;
    auto present = [&](const cpvk_frame &f) {
        if (static_cast<uint32_t>(f.slot >> 8) != (generation & 0x7FFFFFu)
            || f.interop_image >= static_cast<int>(imported.size()))
            importNew();
        if (static_cast<uint32_t>(f.slot >> 8) != (generation & 0x7FFFFFu) || f.interop_image < 0
            || f.interop_image >= static_cast<int>(imported.size())) {
            std::printf("  FAIL frame of image %d not importable (generation %u)\n", f.interop_image, generation);
            ++failures;
            cpvk_release_frame(p, f.slot);
            return;
        }
        Imported &im = imported[static_cast<size_t>(f.interop_image)];
        gl.waitSemaphore(im.ready, 0, nullptr, 1, &im.tex, &layout);
        if (front >= 0 && front != f.interop_image) {
            Imported &old = imported[static_cast<size_t>(front)];
            gl.signalSemaphore(old.done, 0, nullptr, 1, &old.tex, &layout);
            glFlush();
            cpvk_release_frame(p, frontSlot);
        }
        front = f.interop_image;
        frontSlot = f.slot;
        ++frames;
        if (!readBack) {
            // First frame: read the texture back (8 bit) and check/dump it.
            readBack = true;
            std::vector<uint8_t> pixels(static_cast<size_t>(w) * h * 4);
            glBindTexture(GL_TEXTURE_2D, im.tex);
            glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            size_t nonBlack = 0;
            size_t transparent = 0;
            for (size_t i = 0; i < pixels.size(); i += 4) {
                nonBlack += (pixels[i] | pixels[i + 1] | pixels[i + 2]) ? 1 : 0;
                transparent += pixels[i + 3] != 255 ? 1 : 0;
            }
            // No alpha swizzle here: the stored alpha itself must be opaque.
            check(transparent == 0, "texture alpha is opaque (read back)");
            // Mostly black content (dome grids) is fine: an empty texture has no pixel at all.
            check(nonBlack > pixels.size() / 4 / 1000, "texture holds the decoded picture (read back)");
            if (const char *dump = std::getenv("CPVK_DUMP")) {
                if (FILE *file = std::fopen(dump, "wb")) {
                    std::fprintf(file, "P6\n%d %d\n255\n", w, h);
                    for (int y = h - 1; y >= 0; --y) {
                        for (int x = 0; x < w; ++x)
                            std::fwrite(&pixels[(static_cast<size_t>(y) * w + x) * 4], 1, 3, file);
                    }
                    std::fclose(file);
                }
            }
        }
    };
    auto run = [&](double duration) {
        const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(duration);
        while (std::chrono::steady_clock::now() < end) {
            cpvk_frame f{};
            if (cpvk_acquire_frame(p, &f))
                present(f);
            glFinish(); // stands in for drawing + SwapBuffers
            std::this_thread::sleep_for(std::chrono::microseconds(16667));
        }
    };

    run(0.3);
    check(frames == 1, "first frame while paused");
    cpvk_set_eof_mode(p, CPVK_EOF_LOOP);
    cpvk_set_paused(p, 0);
    frames = 0;
    run(seconds);
    s = status(p);
    const double expected = seconds * std::min(s.fps, 60.0);
    std::printf("  presented %d frames (expected ~%.0f), dropped %llu\n", frames, expected,
                static_cast<unsigned long long>(s.frames_dropped));
    check(frames >= expected * 0.9, "realtime playback through interop");
    cpvk_seek(p, s.duration * 0.5);
    frames = 0;
    run(1.0);
    check(frames > 0, "frames after seek (semaphores keep cycling)");

    // Scrubbing while paused: every seek must present the frame at its target, with the
    // images still cycling although the clock stands still.
    cpvk_set_paused(p, 1);
    run(0.2);
    const double scrub[] = {1.0, s.duration * 0.25, s.duration * 0.75, 2.0, 0.5};
    for (double target : scrub) {
        cpvk_seek(p, target);
        frames = 0;
        double lastPts = -1.0;
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
        while (std::chrono::steady_clock::now() < end) {
            cpvk_frame f{};
            if (cpvk_acquire_frame(p, &f)) {
                present(f);
                lastPts = f.pts;
            }
            glFinish();
            std::this_thread::sleep_for(std::chrono::microseconds(16667));
        }
        std::printf("  paused seek to %.3f: %d frame(s), pts %.3f\n", target, frames, lastPts);
        check(frames >= 1 && std::fabs(lastPts - target) < 0.1, "paused seek presents the target frame (interop)");
    }

    // A synced cluster re-sends the paused position every frame (dirty time): repeating
    // the same seek must not keep restarting the timeline before a frame is shown.
    {
        const double target = s.duration * 0.6;
        frames = 0;
        double lastPts = -1.0;
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
        while (std::chrono::steady_clock::now() < end) {
            cpvk_seek(p, target);
            cpvk_frame f{};
            if (cpvk_acquire_frame(p, &f)) {
                present(f);
                lastPts = f.pts;
            }
            glFinish();
            std::this_thread::sleep_for(std::chrono::microseconds(16667));
        }
        std::printf("  paused seek to %.3f repeated every frame: %d frame(s), pts %.3f\n", target, frames, lastPts);
        check(frames >= 1 && std::fabs(lastPts - target) < 0.1, "repeated paused seek presents the target frame");
    }

    // End of file in pause mode, then a seek: the filter graph got EOF and is rebuilt. Its
    // output pool is new, and so are the shared images (direct): a new generation.
    {
        const uint32_t before = generation;
        cpvk_set_eof_mode(p, CPVK_EOF_PAUSE);
        cpvk_seek(p, std::max(0.0, s.duration - 0.5));
        cpvk_set_paused(p, 0);
        run(1.5);
        check(status(p).eof == 1, "reached the end (pause mode)");
        cpvk_seek(p, 1.0);
        frames = 0;
        run(0.5);
        std::printf("  seek after the end: %d frame(s), generation %u -> %u\n", frames, before, generation);
        check(frames >= 1, "frames after the filter graph was rebuilt");
        cpvk_set_eof_mode(p, CPVK_EOF_LOOP);
    }
    // Reopening the file: a new filter graph (and pool) for an output of the same size.
    {
        const uint32_t before = generation;
        cpvk_open(p, path);
        frames = 0;
        run(1.0);
        std::printf("  reopened: %d frame(s), generation %u -> %u\n", frames, before, generation);
        check(frames >= 1, "frames after reopening");
        cpvk_set_paused(p, 0);
        frames = 0;
        run(1.0);
        check(frames >= std::min(s.fps, 60.0) * 0.8, "realtime after reopening");
    }

    std::printf("  %zu images imported in generation %u (%d generation(s)), GL error 0x%x\n", imported.size(),
                generation, generations, glError);
    check(!imported.empty() && glError == GL_NO_ERROR, "images imported into OpenGL");

    cpvk_destroy(p);
    dropImported();
    wglMakeCurrent(nullptr, nullptr);
    wglDeleteContext(rc);
    ReleaseDC(hwnd, dc);
    DestroyWindow(hwnd);
    std::printf("%s (%d failures)\n", failures ? "FAILED" : "ALL PASSED", failures);
    return failures ? 1 : 0;
}
#endif

} // namespace

int main(int argc, char **argv) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2) {
        std::printf("usage: %s <file> [seconds] [rgba8|rgba16|rgbaf16|rgb10a2] [maxW maxH]\n", argv[0]);
        return 2;
    }
    const char *path = argv[1];
    const double seconds = argc > 2 ? std::atof(argv[2]) : 3.0;
    int format = CPVK_FMT_AUTO;
    if (argc > 3) {
        if (!std::strcmp(argv[3], "rgba8"))
            format = CPVK_FMT_RGBA8;
        else if (!std::strcmp(argv[3], "rgba16"))
            format = CPVK_FMT_RGBA16;
        else if (!std::strcmp(argv[3], "rgbaf16"))
            format = CPVK_FMT_RGBAF16;
        else if (!std::strcmp(argv[3], "rgb10a2"))
            format = CPVK_FMT_RGB10A2;
    }

    std::printf("ABI %d, %s\n", cpvk_abi_version(), cpvk_version_string());
    cpvk_set_log_callback(&logCallback, nullptr, CPVK_LOG_INFO);
#ifdef _WIN32
    if (std::getenv("CPVK_GLTEST"))
        return runGlInteropTest(path, seconds, format);
#endif

    cpvk_media_info info{};
    info.struct_size = sizeof(info);
    if (cpvk_probe(path, &info) != 0) {
        std::printf("probe failed\n");
        return 1;
    }
    std::printf("probe: %s (%s) %s %dx%d %.3f fps %.2f s, primaries=%s trc=%s, vulkan hwaccel=%d\n", info.codec,
                info.profile, info.pix_fmt, info.width, info.height, info.fps, info.duration, info.color_primaries,
                info.color_trc, info.hw_decode_supported);

    cpvk_config config{};
    config.struct_size = sizeof(config);
    config.hw_decode = 1;
    config.pixel_format = format;
    config.max_width = argc > 5 ? std::atoi(argv[4]) : 0;
    config.max_height = argc > 5 ? std::atoi(argv[5]) : 0;
    config.queue_frames = 4;
    // CPVK_READ_AHEAD_MB: reader thread buffer (-1 = off, 0 = default).
    if (const char *readAhead = std::getenv("CPVK_READ_AHEAD_MB"))
        config.read_ahead_mb = std::atoi(readAhead);
    // CPVK_EXTERNAL=1: caller owned output buffers, as C-Play's mapped pixel unpack buffers.
    const bool external = std::getenv("CPVK_EXTERNAL") != nullptr;
    config.external_buffers = external ? 1 : 0;
    cpvk_player *p = cpvk_create(&config);

    const auto t0 = std::chrono::steady_clock::now();
    cpvk_open(p, path);
    // Another open while the first one still creates the Vulkan device: the interrupted open must
    // not count as a failure of the new file (waitOpened() below).
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    cpvk_open(p, path);
    std::vector<std::vector<uint8_t>> buffers;
    if (external) {
        cpvk_status st{};
        for (int i = 0; i < 4000 && st.width == 0 && !st.failed; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
            st = status(p);
        }
        std::vector<void *> pointers;
        for (int i = 0; i < 4; ++i) {
            buffers.emplace_back(static_cast<size_t>(st.stride) * st.height);
            pointers.push_back(buffers.back().data());
        }
        std::printf("external buffers: 4 x %d bytes\n", st.stride * st.height);
        cpvk_set_output_buffers(p, 4, pointers.data(), static_cast<size_t>(st.stride) * st.height);
    }
    if (!waitOpened(p, 20.0)) {
        cpvk_destroy(p);
        return 1;
    }
    cpvk_status s = status(p);
    std::printf("opened in %.0f ms: %s, %s decoding, output %dx%d fmt=%d stride=%d, duration %.2f\n",
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(), s.codec,
                s.hw_decoding ? "Vulkan" : "software", s.width, s.height, s.pixel_format, s.stride, s.duration);

    std::printf("-- paused: first frame shown, clock still\n");
    RunStats r = renderFor(p, 0.3);
    s = status(p);
    check(r.frames == 1 && r.firstPts < 0.001, "one frame at 0 while paused");
    check(s.position < 0.001, "clock does not run while paused");

    std::printf("-- play %.1f s (loop mode)\n", seconds);
    cpvk_set_eof_mode(p, CPVK_EOF_LOOP);
    cpvk_set_paused(p, 0);
    const uint64_t bytesBefore = s.bytes_read;
    r = renderFor(p, seconds);
    s = status(p);
    const double expected = s.fps > 0 ? seconds * std::min(s.fps, 60.0) : 0.0;
    std::printf("  presented %d frames (expected ~%.0f), dropped %llu, position %.3f\n", r.frames, expected,
                static_cast<unsigned long long>(s.frames_dropped), s.position);
    std::printf("  read %.1f MB from the file (%.1f MB/s)\n", (s.bytes_read - bytesBefore) / 1.0e6,
                (s.bytes_read - bytesBefore) / 1.0e6 / seconds);
    check(s.bytes_read > bytesBefore, "bytes read from the file are counted");
    check(expected <= 0 || r.frames >= expected * 0.9, "realtime playback (>= 90% of frames)");
    if (s.duration > seconds)
        check(r.backwards == 0, "frames in order");

    std::printf("-- seek to 50%% while playing\n");
    const double target = s.duration * 0.5;
    cpvk_seek(p, target);
    r = renderFor(p, 0.5);
    s = status(p);
    std::printf("  first pts after seek %.3f, position %.3f\n", r.firstPts, s.position);
    check(std::fabs(r.firstPts - target) < 0.1, "first frame after seek at the target");

    if (s.duration > s.position + 2.0) {
        // A node far behind its master: the clock moves ahead of the decoder. Late frames of
        // intra only codecs are skipped without decoding, so it catches up at once.
        std::printf("-- clock 1.5 s ahead of the decoder (slow node)\n");
        const uint64_t droppedBefore = s.frames_dropped;
        const double jumpTo = s.position + 1.5;
        cpvk_adjust_clock(p, 1.5);
        const auto t0 = std::chrono::steady_clock::now();
        double caughtUp = -1.0;
        int between = 0;
        while (std::chrono::steady_clock::now() - t0 < std::chrono::seconds(2)) {
            cpvk_frame f{};
            if (cpvk_acquire_frame(p, &f)) {
                cpvk_release_frame(p, f.slot);
                if (f.pts >= jumpTo - 0.05) {
                    caughtUp = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                    break;
                }
                ++between;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        s = status(p);
        std::printf("  caught up after %.0f ms, %d older frames shown, %llu dropped\n", caughtUp, between,
                    static_cast<unsigned long long>(s.frames_dropped - droppedBefore));
        check(caughtUp >= 0.0 && caughtUp < 500.0, "caught up with the clock");
    }

    std::printf("-- pause, seek to 1.0 s\n");
    cpvk_set_paused(p, 1);
    cpvk_seek(p, 1.0);
    r = renderFor(p, 0.4);
    s = status(p);
    check(r.frames == 1 && std::fabs(r.firstPts - 1.0) < 0.05, "paused seek shows the target frame");
    check(std::fabs(s.position - 1.0) < 0.05, "paused position stays at the target");

    if (s.duration > 0 && s.duration < 10.0) {
        std::printf("-- loop over the end\n");
        cpvk_seek(p, s.duration - 0.5);
        cpvk_set_paused(p, 0);
        r = renderFor(p, 1.0);
        s = status(p);
        std::printf("  backwards jumps %d, first pts %.3f, position %.3f\n", r.backwards, r.firstPts, s.position);
        // A header duration longer than the video puts the seek past the last frame: then the
        // first frame shown is already the start (no backwards jump), a whole second before.
        const bool pastEnd = r.backwards == 0 && r.frames > 0 && r.firstPts < 0.1;
        check((r.backwards == 1 || pastEnd) && s.position < (pastEnd ? 1.2 : 0.7), "wrapped to the start once");

        std::printf("-- A-B loop 0.5..1.0\n");
        cpvk_set_loop_range(p, 0.5, 1.0, 1);
        cpvk_seek(p, 0.5);
        r = renderFor(p, 1.2);
        s = status(p);
        std::printf("  backwards jumps %d, position %.3f\n", r.backwards, s.position);
        check(r.backwards >= 1 && s.position >= 0.45 && s.position < 1.05, "A-B loop stays in range");

        std::printf("-- seek past B in the A-B loop\n");
        cpvk_seek(p, 2.0);
        r = renderFor(p, 0.8);
        s = status(p);
        std::printf("  frames %d, first pts %.3f, position %.3f\n", r.frames, r.firstPts, s.position);
        check(r.frames > 0 && r.firstPts >= 0.45 && r.firstPts < 1.05 && s.position >= 0.45 && s.position < 1.05,
              "seek past B loops to A");
        cpvk_set_loop_range(p, 0, 0, 0);

        std::printf("-- pause at end\n");
        cpvk_set_eof_mode(p, CPVK_EOF_PAUSE);
        cpvk_seek(p, s.duration - 0.3);
        r = renderFor(p, 0.8);
        s = status(p);
        check(s.eof && s.paused, "paused at end");
        check(std::fabs(s.position - s.duration) < 0.1, "position at the end");

        // The decoder idles at the end, so nothing but the mode change starts the next pass.
        std::printf("-- loop mode after stopping at the end\n");
        cpvk_set_eof_mode(p, CPVK_EOF_LOOP);
        r = renderFor(p, 0.3);
        s = status(p);
        check(r.frames == 0 && std::fabs(s.position - s.duration) < 0.1, "the last frame stays while paused");
        cpvk_set_paused(p, 0);
        r = renderFor(p, 1.0);
        s = status(p);
        std::printf("  frames %d, first pts %.3f, position %.3f\n", r.frames, r.firstPts, s.position);
        check(r.frames > 5 && r.firstPts < 0.1 && !s.eof && !s.paused, "plays on from the start");

        std::printf("-- loop mode just before the end, the decoder is there already\n");
        cpvk_set_eof_mode(p, CPVK_EOF_CONTINUE);
        cpvk_set_paused(p, 1);
        cpvk_seek(p, s.duration - 1.5 / std::max(1.0, s.fps));
        renderFor(p, 0.4);
        cpvk_set_eof_mode(p, CPVK_EOF_LOOP);
        cpvk_set_paused(p, 0);
        r = renderFor(p, 1.0);
        s = status(p);
        std::printf("  frames %d, position %.3f\n", r.frames, s.position);
        check(r.frames > 5 && !s.eof, "loops over the end");
    }

    std::printf("-- reopen\n");
    cpvk_open(p, path);
    check(waitOpened(p, 20.0), "reopened");
    r = renderFor(p, 0.2);
    check(r.frames == 1 && r.firstPts < 0.001, "reopened at 0");

    cpvk_destroy(p);
    std::printf("%s (%d failures)\n", failures ? "FAILED" : "ALL PASSED", failures);
    return failures ? 1 : 0;
}
