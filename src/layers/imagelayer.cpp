/*
 * SPDX-FileCopyrightText:
 * 2024-2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "imagelayer.h"
#include "imagesettings.h"
#include "../utils/utf8path.h"
#include <QFile>
#include <QString>
#include <sgct/opengl.h>

#ifdef WUFFS_SUPPORT
#include "../utils/wuffsimage.h"
#endif

#ifdef SAIL_SUPPORT
#include <sail-c++/sail-c++.h>
#endif

#include <algorithm>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <format>
#include <limits>
#include <system_error>
#include <utility>

std::atomic_int ImageLayer::s_lastKnownGpuMemoryKB{0};
std::mutex ImageLayer::s_pendingTexDeleteMutex;
std::vector<unsigned int> ImageLayer::s_pendingTexToDelete;
std::vector<unsigned int> ImageLayer::s_pendingBufToDelete;

namespace {
// First-frame uploads are spread over render frames so that a large image (64 MB for a
// 4096x4096 dome image) does not stall one frame. Each render thread may copy this many bytes
// of pixel data per frame, shared by all image layers it updates.
constexpr std::size_t kUploadBytesPerFrame = 16u * 1024u * 1024u;
// Frames up to this size are uploaded directly; larger ones go through a pixel buffer object.
constexpr std::size_t kPboMinBytes = 4u * 1024u * 1024u;
// Layers are updated in one burst per frame, so a budget older than this belongs to an earlier frame.
constexpr auto kUploadBudgetPeriod = std::chrono::milliseconds(5);

thread_local std::size_t t_uploadBytesLeft = kUploadBytesPerFrame;
thread_local std::chrono::steady_clock::time_point t_uploadBudgetStart{};

void refreshUploadBudget() {
    const auto now = std::chrono::steady_clock::now();
    if (now - t_uploadBudgetStart >= kUploadBudgetPeriod) {
        t_uploadBytesLeft = kUploadBytesPerFrame;
        t_uploadBudgetStart = now;
    }
}

// Grants up to wanted bytes of this frame's budget.
std::size_t takeUploadBudget(std::size_t wanted) {
    refreshUploadBudget();
    const std::size_t granted = std::min(wanted, t_uploadBytesLeft);
    t_uploadBytesLeft -= granted;
    return granted;
}

// Grants all of bytes, or nothing. A fresh budget is always granted, so progress is guaranteed.
bool takeWholeUploadBudget(std::size_t bytes) {
    refreshUploadBudget();
    if (bytes <= t_uploadBytesLeft || t_uploadBytesLeft == kUploadBytesPerFrame) {
        t_uploadBytesLeft -= std::min(bytes, t_uploadBytesLeft);
        return true;
    }
    return false;
}
} // namespace

// Defined by glad when built with GL extensions, otherwise not.
#ifndef GL_GPU_MEMORY_INFO_TOTAL_AVAILABLE_MEMORY_NVX
#define GL_GPU_MEMORY_INFO_TOTAL_AVAILABLE_MEMORY_NVX 0x9048
#endif
#ifndef GL_VBO_FREE_MEMORY_ATI
#define GL_VBO_FREE_MEMORY_ATI 0x87FB
#endif

static int queryTotalGpuMemoryKB() {
    GLint totalMemKB = 0;
    glGetIntegerv(GL_GPU_MEMORY_INFO_TOTAL_AVAILABLE_MEMORY_NVX, &totalMemKB);
    if (glGetError() == GL_NO_ERROR && totalMemKB > 0) {
        ImageLayer::s_lastKnownGpuMemoryKB = totalMemKB;
        return totalMemKB;
    }
    while (glGetError() != GL_NO_ERROR) {}
    GLint amdInfo[4] = {0, 0, 0, 0};
    glGetIntegerv(GL_VBO_FREE_MEMORY_ATI, amdInfo);
    if (glGetError() == GL_NO_ERROR && amdInfo[0] > 0) {
        ImageLayer::s_lastKnownGpuMemoryKB = amdInfo[0];
        return amdInfo[0];
    }
    while (glGetError() != GL_NO_ERROR) {}
    return 0;
}

#ifdef SAIL_SUPPORT
static void resolveGLFormats(sail::image& img, GLenum& glFormat, GLenum& glInternalFormat, int& pixelSize) {
    SailPixelFormat fmt = img.pixel_format();
    switch (fmt) {
        case SAIL_PIXEL_FORMAT_BPP24_RGB:  glFormat = GL_RGB;  glInternalFormat = GL_RGB8;  pixelSize = 3; break;
        case SAIL_PIXEL_FORMAT_BPP24_BGR:  glFormat = GL_BGR;  glInternalFormat = GL_RGB8;  pixelSize = 3; break;
        case SAIL_PIXEL_FORMAT_BPP32_RGBA: glFormat = GL_RGBA; glInternalFormat = GL_RGBA8; pixelSize = 4; break;
        case SAIL_PIXEL_FORMAT_BPP32_BGRA: glFormat = GL_BGRA; glInternalFormat = GL_RGBA8; pixelSize = 4; break;
        default:
            img.convert(SAIL_PIXEL_FORMAT_BPP32_RGBA);
            glFormat = GL_RGBA; glInternalFormat = GL_RGBA8; pixelSize = 4; break;
    }
}
#endif

static ImageLayer::ImageDecoder configuredImageDecoder() {
    const QString decoder = ImageSettings::imageDecoder().trimmed();
    if (decoder.compare(QStringLiteral("Auto"), Qt::CaseInsensitive) == 0)
        return ImageLayer::ImageDecoder::Auto;
#ifdef WUFFS_SUPPORT
    if (decoder.compare(QStringLiteral("Wuffs"), Qt::CaseInsensitive) == 0)
        return ImageLayer::ImageDecoder::Wuffs;
#endif
#ifdef SAIL_SUPPORT
    if (decoder.compare(QStringLiteral("Sail"), Qt::CaseInsensitive) == 0)
        return ImageLayer::ImageDecoder::Sail;
#endif
    if (decoder.compare(QStringLiteral("Sgct"), Qt::CaseInsensitive) == 0)
        return ImageLayer::ImageDecoder::Sgct;

#ifdef WUFFS_SUPPORT
    return ImageLayer::ImageDecoder::Wuffs;
#else
    return ImageLayer::ImageDecoder::Sgct;
#endif
}

static const char* decoderName(ImageLayer::ImageDecoder decoder) {
    switch (decoder) {
        case ImageLayer::ImageDecoder::Wuffs: return "Wuffs";
        case ImageLayer::ImageDecoder::Sail: return "SAIL";
        case ImageLayer::ImageDecoder::Sgct:
        default: return "SGCT";
    }
}

static bool sgctSupportedExtension(const std::filesystem::path& path) {
    std::string extension = pathToUtf8(path.extension());
    std::ranges::transform(extension, extension.begin(), [](unsigned char character) {
        return static_cast<char>(std::tolower(character));
    });
    return extension == ".png" || extension == ".jpg" || extension == ".jpeg" || extension == ".tga";
}

bool ImageLayer::supportsExtension(const std::filesystem::path& file) {
#if defined(WUFFS_SUPPORT) || defined(SAIL_SUPPORT)
    const ImageDecoder decoder = configuredImageDecoder();
#endif
#ifdef WUFFS_SUPPORT
    if ((decoder == ImageDecoder::Auto || decoder == ImageDecoder::Wuffs) && WuffsImage::isSupportedExtension(file))
        return true;
#endif
#ifdef SAIL_SUPPORT
    if ((decoder == ImageDecoder::Auto || decoder == ImageDecoder::Sail) && file.has_extension()
        && sail::codec_info::from_extension(pathToUtf8(file.extension()).substr(1)).is_valid())
        return true;
#endif
    return sgctSupportedExtension(file);
}

static bool enqueueDecodedFrame(const std::shared_ptr<ImageLayer::ThreadContext>& ctx,
                                ImageLayer::FrameData frame,
                                int maxBuffered) {
    std::unique_lock<std::mutex> lock(ctx->queueMutex);
    ctx->queueNotFull.wait(lock, [&]() {
        return static_cast<int>(ctx->frameQueue.size()) < maxBuffered || ctx->abortRequested;
    });
    if (ctx->abortRequested)
        return false;
    ctx->frameQueue.push_back(std::move(frame));
    ctx->usingFrameQueue = true;
    return true;
}

#ifdef WUFFS_SUPPORT
static bool loadWuffsImage(const std::shared_ptr<ImageLayer::ThreadContext>& ctx, int maxBuffered) {
    WuffsImage::Image image;
    std::string error;
    if (!WuffsImage::decodeRgbaFile(utf8Path(ctx->filename), image, &error)) {
        sgct::Log::Warning(std::format("ImageLayer '{}': Wuffs decode failed for '{}': {}",
            ctx->identifier, ctx->filename, error));
        return false;
    }

    ImageLayer::FrameData frame;
    frame.width = image.width;
    frame.height = image.height;
    frame.bytesPerLine = static_cast<unsigned int>(static_cast<std::size_t>(image.width) * 4u);
    frame.glFormat = GL_RGBA;
    frame.glInternalFormat = GL_RGBA8;
    frame.delayMs = -1;
    frame.pixels = std::move(image.rgba);

    if (!enqueueDecodedFrame(ctx, std::move(frame), maxBuffered))
        return false;

    ctx->totalFrameCount = 1;
    ctx->allFramesLoaded = true;
    ctx->usedWuffs = true;
    sgct::Log::Info(std::format("ImageLayer '{}': Loaded image with Wuffs: {}", ctx->identifier, ctx->filename));
    return true;
}
#endif

// Background loader. Captures ThreadContext via shared_ptr so it safely outlives ImageLayer.
auto loadImageAsync = [](std::shared_ptr<ImageLayer::ThreadContext> ctx, int maxBuffered) {
    ctx->threadDone = false;
    ctx->threadRunning = true;
    ctx->totalFrameCount = 0;
    ctx->allFramesLoaded = false;
    ctx->multiFrame = false;
    ctx->animated = false;
    ctx->usingFrameQueue = false;
    ctx->imageDone = false;
    ctx->uploadDone = false;

    bool loadedWithSelectedDecoder = false;

#ifdef WUFFS_SUPPORT
    ctx->usedWuffs = false;
    if (ctx->decoder == ImageLayer::ImageDecoder::Wuffs && !ctx->abortRequested) {
        loadedWithSelectedDecoder = loadWuffsImage(ctx, maxBuffered);
    }
#else
    if (ctx->decoder == ImageLayer::ImageDecoder::Wuffs) {
        sgct::Log::Warning(std::format("ImageLayer '{}': Wuffs decoder was selected but C-Play was built without Wuffs support", ctx->identifier));
    }
#endif

#ifdef SAIL_SUPPORT
    ctx->usedSail = false;
    if (ctx->decoder == ImageLayer::ImageDecoder::Sail && !ctx->abortRequested) {
        try {
        bool firstPass = true;
        int firstPassFrameCount = 0;
        int firstPassAnimatedFrames = 0;

        while (!ctx->abortRequested) {
            // SAIL takes UTF-8 paths, also on Windows (verified with SAIL 1.2.0).
            sail::image_input input(ctx->filename);
            int passFrameIndex = 0;

            while (!ctx->abortRequested) {
                sail::image sailImg;
                sail_status_t status = input.next_frame(&sailImg);
                if (status == SAIL_ERROR_NO_MORE_FRAMES) break;
                if (status != SAIL_OK) {
                    sgct::Log::Warning(std::format("ImageLayer '{}': next_frame failed with status {}",
                        ctx->identifier, static_cast<int>(status)));
                    break;
                }

                GLenum glFormat = GL_RGBA, glInternalFormat = GL_RGBA8;
                int pixelSize = 4;
                resolveGLFormats(sailImg, glFormat, glInternalFormat, pixelSize);

                int w = sailImg.width(), h = sailImg.height();
                unsigned int bytesPerLine = sailImg.bytes_per_line();
                int delayMs = sailImg.delay();
                size_t rowBytes = static_cast<size_t>(w) * pixelSize;
                size_t dataSize = rowBytes * h;

                ImageLayer::FrameData frame;
                frame.width = w; frame.height = h;
                frame.bytesPerLine = static_cast<unsigned int>(rowBytes);
                frame.glFormat = static_cast<unsigned int>(glFormat);
                frame.glInternalFormat = static_cast<unsigned int>(glInternalFormat);
                frame.delayMs = delayMs;
                frame.pixels.resize(dataSize);

                const unsigned char* src = reinterpret_cast<const unsigned char*>(sailImg.pixels());
                if (bytesPerLine == static_cast<unsigned int>(rowBytes)) {
                    std::memcpy(frame.pixels.data(), src, dataSize);
                } else {
                    for (int y = 0; y < h; y++)
                        std::memcpy(frame.pixels.data() + static_cast<size_t>(y) * rowBytes,
                                    src + static_cast<size_t>(y) * bytesPerLine, rowBytes);
                }

                if (!enqueueDecodedFrame(ctx, std::move(frame), maxBuffered)) break;
                ctx->usedSail = true;

                ++passFrameIndex;
                if (firstPass) {
                    firstPassFrameCount = passFrameIndex;
                    ctx->totalFrameCount = firstPassFrameCount;
                    if (firstPassFrameCount > 1) ctx->multiFrame = true;
                    if (delayMs >= 0) {
                        ++firstPassAnimatedFrames;
                        if (firstPassFrameCount > 1 || firstPassAnimatedFrames > 1) ctx->animated = true;
                    }
                }
            }

            if (firstPass) {
                ctx->allFramesLoaded = true;
                firstPass = false;
                if (firstPassFrameCount <= 1) break;
                sgct::Log::Info(std::format("ImageLayer '{}': Loaded {} image frame(s), looping enabled",
                    ctx->identifier, firstPassFrameCount));
            }
            if (firstPassFrameCount <= 1) break;
            // The file is gone: look for it again now and then, not as fast as possible.
            for (int i = 0; passFrameIndex == 0 && i < 10 && !ctx->abortRequested; ++i)
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        loadedWithSelectedDecoder = ctx->usedSail;
        } catch (...) {
            ctx->usedSail = false;
        }
    }
#else
    if (ctx->decoder == ImageLayer::ImageDecoder::Sail) {
        sgct::Log::Warning(std::format("ImageLayer '{}': SAIL decoder was selected but C-Play was built without SAIL support", ctx->identifier));
    }
#endif

    if (!loadedWithSelectedDecoder && !ctx->abortRequested) {
        if (ctx->decoder != ImageLayer::ImageDecoder::Sgct) {
            sgct::Log::Warning(std::format("ImageLayer '{}': Falling back to SGCT image loading for '{}'", ctx->identifier, ctx->filename));
        }
        // SGCT's filename overload narrows the path before opening it on Windows.
        try {
            QFile file(QString::fromStdString(ctx->filename));
            if (file.open(QIODevice::ReadOnly)) {
                const qint64 size = file.size();
                if (size > 0 && size <= std::numeric_limits<int>::max()) {
                    QByteArray bytes = file.read(size);
                    if (bytes.size() == size) {
                        ctx->img.load(reinterpret_cast<unsigned char*>(bytes.data()),
                                      static_cast<int>(bytes.size()));
                        ctx->imageDone = true;
                    }
                }
            }
        } catch (...) {
            ctx->img = sgct::Image();
        }
    }

    ctx->allFramesLoaded = true;

    if (!ctx->usingFrameQueue || ctx->totalFrameCount == 0) {
        if (ctx->imageDone) {
            while (!ctx->uploadDone && !ctx->abortRequested)
                std::this_thread::yield();
        }
        ctx->img = sgct::Image();
    }

    // Report a total decode failure to the render thread: no frame was queued and the SGCT
    // fallback produced no image. Written before threadDone is set, so a reader that observes
    // threadDone (acquire) sees it via the atomic's happens-before edge.
    if (!ctx->usingFrameQueue.load() && !ctx->imageDone.load())
        ctx->loadError = "could not decode image";
    else
        ctx->loadError.clear();

    ctx->threadDone = true;
    ctx->threadRunning = false;
};

// ---------------------------------------------------------------------------

ImageLayer::ImageLayer(std::string identifier)
    : m_identifier(identifier) {
    setType(BaseLayer::LayerType::IMAGE);
}

ImageLayer::~ImageLayer() {
    signalAndDetachThread(true);
    m_ctx.reset();
    cancelStagedUpload();

    // Defer GL resource deletion to the next render-thread processPendingGLCleanup() call.
    releaseTexRing();
    if (renderData.texId > 0 && !m_usingTexRing) {
        std::lock_guard<std::mutex> lock(s_pendingTexDeleteMutex);
        s_pendingTexToDelete.push_back(renderData.texId);
        renderData.texId = 0;
    }
}

void ImageLayer::initialize() {
    m_hasInitialized = true;
}

void ImageLayer::update(bool updateRendering) {
    const std::string currentPath = filepath();
    const bool fileChanged = m_ctx ? (m_ctx->filename != currentPath) : !currentPath.empty();
    if (updateRendering || !ready())
        processImageUpload(currentPath, fileChanged);
    if (updateRendering && ready())
        updateFrame();
}

void ImageLayer::updateFrame() {
    if (!m_ctx || !m_ctx->multiFrame || !ready())
        return;

    if (m_ctx->animated && m_currentDelayMs > 0) {
        auto now = std::chrono::steady_clock::now();
        int elapsedMs = static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(now - m_lastFrameTime).count());
        if (elapsedMs < m_currentDelayMs)
            return;
    }

    FrameData frame;
    bool gotFrame = false;
    {
        std::lock_guard<std::mutex> lock(m_ctx->queueMutex);
        if (!m_ctx->frameQueue.empty()) {
            frame = std::move(m_ctx->frameQueue.front());
            m_ctx->frameQueue.pop_front();
            gotFrame = true;
        }
    }

    if (!gotFrame && m_ctx->allFramesLoaded && m_hasFirstFrame && !m_firstFrame.pixels.empty()
            && m_ctx->totalFrameCount > 1 && m_currentFrameIndex >= m_ctx->totalFrameCount) {
        frame = m_firstFrame;
        gotFrame = true;
    }

    if (gotFrame) {
        m_ctx->queueNotFull.notify_one();
        uploadFrameToGPU(frame, true);
        m_currentDelayMs = frame.delayMs;
        m_lastFrameTime = std::chrono::steady_clock::now();

        if (!m_hasFirstFrame) {
            m_firstFrame = frame;
            m_hasFirstFrame = true;
            m_currentFrameIndex = 1;
        } else {
            int next = m_currentFrameIndex + 1;
            if (m_ctx->totalFrameCount > 0 && next > m_ctx->totalFrameCount) next = 1;
            m_currentFrameIndex = next;
        }
    }
}

bool ImageLayer::ready() const {
    if (!m_ctx) return false;
    if (m_ctx->usingFrameQueue) {
        if (renderData.texId == 0) return false;
        if (m_ctx->allFramesLoaded) return true;
        std::lock_guard<std::mutex> lock(m_ctx->queueMutex);
        return static_cast<int>(m_ctx->frameQueue.size()) >= kMaxBufferedFrames;
    }
    return !m_ctx->filename.empty() && m_ctx->threadDone && renderData.texId > 0;
}

void ImageLayer::collectLoadStatus() {
    if (!m_ctx)
        return; // no active load - processImageUpload() manages the state there
    const std::string path = m_ctx->filename;
    if (path.empty()) {
        clearLoadError();
        return;
    }
    if (ready()) {
        clearLoadError(); // successful texture upload - any reported failure is stale
        return;
    }
    if (m_ctx->threadDone.load() && !m_ctx->usingFrameQueue.load() && !m_ctx->imageDone.load())
        setLoadError(path, m_ctx->loadError.empty() ? "could not decode image" : m_ctx->loadError);
}

bool ImageLayer::hasTexture() const { return true; }

int ImageLayer::frameCount() const {
    return m_ctx ? m_ctx->totalFrameCount.load() : 0;
}

int ImageLayer::currentFrameIndex() const { return m_currentFrameIndex; }

bool ImageLayer::isAnimated() const {
    return m_ctx ? m_ctx->animated.load() : false;
}

int ImageLayer::lastKnownGpuMemoryKB() { return s_lastKnownGpuMemoryKB; }

/*static*/ void ImageLayer::processPendingGLCleanup() {
    std::lock_guard<std::mutex> lock(s_pendingTexDeleteMutex);
    if (!s_pendingTexToDelete.empty()) {
        glDeleteTextures(static_cast<GLsizei>(s_pendingTexToDelete.size()),
                         s_pendingTexToDelete.data());
        s_pendingTexToDelete.clear();
    }
    if (!s_pendingBufToDelete.empty()) {
        // Deleting a mapped buffer unmaps it.
        glDeleteBuffers(static_cast<GLsizei>(s_pendingBufToDelete.size()),
                        s_pendingBufToDelete.data());
        s_pendingBufToDelete.clear();
    }
}

bool ImageLayer::processImageUpload(std::string filename, bool forceUpdate) {
    processPendingGLCleanup(); // called from render thread � safe to delete textures here
    std::lock_guard<std::mutex> lock(m_updateMutex);
    handleAsyncImageUpload();

    if (forceUpdate) {
        if (filename.empty()) {
            sgct::Log::Info("Clearing background");
            signalAndDetachThread();
            m_ctx.reset();
            cancelStagedUpload();
            renderData.texId = 0; renderData.width = 0; renderData.height = 0;
            releaseTexRing();
            clearLoadError(); // no media assigned anymore - drop any reported failure
        } else {
            ImageLayer::ImageDecoder decoderToUse;
            std::string loadErr;
            if (fileIsImage(filename, decoderToUse, &loadErr)) {
                signalAndDetachThread();
                cancelStagedUpload();

                m_hasFirstFrame = false;
                m_firstFrame = FrameData();
                m_currentDelayMs = 0;
                m_currentFrameIndex = 0;
                renderData.texId = 0; renderData.width = 0; renderData.height = 0;
                releaseTexRing();

                m_ctx = std::make_shared<ThreadContext>();
                m_ctx->filename = filename;
                m_ctx->identifier = m_identifier;
                m_ctx->decoder = decoderToUse;

                sgct::Log::Info(std::format("Loading new {} image asynchronously with {}: {}",
                    m_identifier, decoderName(m_ctx->decoder), filename));
                m_thread = std::make_unique<std::thread>([ctx = m_ctx, maxBuffered = kMaxBufferedFrames] {
                    try {
                        loadImageAsync(ctx, maxBuffered);
                    } catch (const std::exception &e) {
                        sgct::Log::Error(std::format("ImageLayer '{}': error while loading: {}", ctx->identifier, e.what()));
                        ctx->loadError = "could not decode image";
                        ctx->threadDone = true;
                        ctx->threadRunning = false;
                    }
                });
                clearLoadError(); // a new attempt is starting - drop any stale failure
                return true;
            } else {
                if (m_ctx) m_ctx->filename = "";
                setLoadError(filename, loadErr.empty() ? "could not load image" : loadErr);
            }
        }
    }
    return false;
}

std::string ImageLayer::loadedFile() {
    return m_ctx ? m_ctx->filename : "";
}

bool ImageLayer::fileIsImage(std::string &filePath, ImageLayer::ImageDecoder& decoder, std::string *error) {
    if (!filePath.empty()) {
        const std::filesystem::path bgPath = utf8Path(filePath);
        std::error_code ec; // e.g. a network drive that is not reachable
        if (std::filesystem::exists(bgPath, ec)) {
            m_lastMissingFileLogged.clear(); // log again should it go missing later
            if (bgPath.has_extension()) {
                std::string bgPathExt = pathToUtf8(bgPath.extension());
                const ImageDecoder dec = configuredImageDecoder();
#ifdef WUFFS_SUPPORT
                if ((dec == ImageDecoder::Auto || dec == ImageDecoder::Wuffs) && WuffsImage::isSupportedExtension(bgPath)) {
                    decoder = ImageDecoder::Wuffs;
                    return true;
                }
#endif
#ifdef SAIL_SUPPORT
                if (dec == ImageDecoder::Auto || dec == ImageDecoder::Sail) {
                    std::string extNoDot = bgPathExt.substr(1);
                    sail::codec_info ci = sail::codec_info::from_extension(extNoDot);
                    if (ci.is_valid()) {
                        decoder = ImageDecoder::Sail;
                        return true;
                    }
                }
#endif
                if (sgctSupportedExtension(bgPath)) {
                    decoder = ImageDecoder::Sgct;
                    return true;
                }

                sgct::Log::Warning(std::format("Image file extension is not supported by selected {} decoder: {}",
                    decoderName(dec), filePath));
                if (error) *error = "unsupported image format";
            } else {
                sgct::Log::Warning(std::format("Image file has no extension: {}", filePath));
                if (error) *error = "unsupported image format";
            }
        } else {
            // A missing file is retried every frame (it may be on a drive that is not
            // available yet), so it is logged once per path.
            if (m_lastMissingFileLogged != filePath) {
                sgct::Log::Warning(std::format("Could not find image file: {}", filePath));
                m_lastMissingFileLogged = filePath;
            }
            if (error) *error = "image file not found";
        }
    } else {
        sgct::Log::Warning(std::format("Image file is empty: {}", filePath));
    }
    return false;
}

void ImageLayer::signalAndDetachThread(bool waitForExit) {
    if (m_ctx) {
        m_ctx->abortRequested = true;
        m_ctx->uploadDone = true;
        {
            std::lock_guard<std::mutex> lock(m_ctx->queueMutex);
            m_ctx->frameQueue.clear();
        }
        m_ctx->queueNotFull.notify_all();
    }
    if (m_thread) {
        if (m_thread->joinable()) {
            if (waitForExit)
                m_thread->join();
            else
                m_thread->detach();
        }
        m_thread.reset();
    }
}

void ImageLayer::handleAsyncImageUpload() {
    if (!m_ctx) return;

    // A still image never loops back to its first frame: drop the CPU copy of its pixels.
    if (!m_firstFrame.pixels.empty() && m_ctx->threadDone && !m_ctx->multiFrame)
        m_firstFrame = FrameData();

    // A first frame being uploaded over several render frames. The loader thread may have
    // finished meanwhile, so this comes before the early return below.
    if (m_staging) {
        if (continueStagedUpload())
            finishFirstFrame();
        return;
    }

    const bool hasQueuedFrames = [this]() {
        std::lock_guard<std::mutex> lock(m_ctx->queueMutex);
        return !m_ctx->frameQueue.empty();
    }();

    if (!m_ctx->threadRunning && !hasQueuedFrames && !m_ctx->imageDone)
        return;

    if (m_ctx->usingFrameQueue || hasQueuedFrames) {
        if (renderData.texId == 0) {
            FrameData frame; bool gotFrame = false;
            {
                std::lock_guard<std::mutex> lock(m_ctx->queueMutex);
                if (!m_ctx->frameQueue.empty()) {
                    frame = std::move(m_ctx->frameQueue.front());
                    m_ctx->frameQueue.pop_front();
                    gotFrame = true;
                }
            }
            if (gotFrame) {
                m_ctx->queueNotFull.notify_one();
                m_staged = std::move(frame);
                m_stagedOffset = 0;
                m_staging = true;
                if (continueStagedUpload())
                    finishFirstFrame();
            }
        }
        if (m_ctx->allFramesLoaded && m_ctx->threadDone) m_ctx->threadRunning = false;
        return;
    }

    if (m_ctx->imageDone && !m_ctx->uploadDone) {
#ifdef SAIL_SUPPORT
        if (m_ctx->usedSail && m_ctx->sailImage) {
            GLuint texId = 0;
            glGenTextures(1, &texId);
            glBindTexture(GL_TEXTURE_2D, texId);
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            GLenum glFormat = static_cast<GLenum>(m_ctx->sailGLFormat);
            int pixelSize = (glFormat == GL_RGB || glFormat == GL_BGR) ? 3 : 4;
            unsigned int bpl = m_ctx->sailImage->bytes_per_line();
            glPixelStorei(GL_UNPACK_ROW_LENGTH, static_cast<int>(bpl) / pixelSize);
            glTexImage2D(GL_TEXTURE_2D, 0,
                static_cast<GLenum>(m_ctx->sailGLInternalFormat),
                m_ctx->sailWidth, m_ctx->sailHeight, 0,
                glFormat, GL_UNSIGNED_BYTE, m_ctx->sailImage->pixels());
            glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            glBindTexture(GL_TEXTURE_2D, 0);
            publishTextureFence();
            renderData.texId = texId;
            renderData.width = m_ctx->sailWidth;
            renderData.height = m_ctx->sailHeight;
            setFlipY(true);
            m_ctx->uploadDone = true;
        } else
#endif
        {
            int imgWidth = m_ctx->img.size().x, imgHeight = m_ctx->img.size().y;
            const unsigned int texId = sgct::TextureManager::instance().loadTexture(std::move(m_ctx->img));
            publishTextureFence();
            renderData.texId = texId;
            renderData.width = imgWidth; renderData.height = imgHeight;
            m_ctx->uploadDone = true;
        }
    } else if (m_ctx->threadDone) {
        m_ctx->threadRunning = false;
        m_ctx->imageDone = false;
        m_ctx->uploadDone = false;
    }
}

void ImageLayer::finishFirstFrame() {
    m_currentDelayMs = m_staged.delayMs;
    m_lastFrameTime = std::chrono::steady_clock::now();
    m_currentFrameIndex = 1;
    if (m_ctx->decoder != ImageDecoder::Sgct) {
        setFlipY(true);
    }
    sgct::Log::Info(std::format("ImageLayer '{}': First frame uploaded ({}x{}, frames so far: {})",
        m_identifier, m_staged.width, m_staged.height, m_ctx->totalFrameCount.load()));
    // Kept for looping multi-frame images only. Wuffs always decodes a single still frame.
    const bool knownStill = m_ctx->decoder == ImageDecoder::Wuffs
        || (m_ctx->allFramesLoaded && !m_ctx->multiFrame);
    if (!m_hasFirstFrame) {
        if (!knownStill) m_firstFrame = std::move(m_staged);
        m_hasFirstFrame = true;
    }
    m_staged = FrameData();
}

bool ImageLayer::continueStagedUpload() {
    const std::size_t totalBytes = m_staged.pixels.size();

    // Small frames, or a PBO that could not be created: upload directly once the budget allows.
    if (totalBytes < kPboMinBytes || m_stagePboFailed) {
        if (!takeWholeUploadBudget(totalBytes))
            return false;
        uploadFrameToGPU(m_staged, m_ctx->multiFrame.load());
        m_staging = false;
        return true;
    }

    if (m_stagePbo == 0) {
        glGenBuffers(1, &m_stagePbo);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, m_stagePbo);
        glBufferData(GL_PIXEL_UNPACK_BUFFER, static_cast<GLsizeiptr>(totalBytes), nullptr, GL_STREAM_DRAW);
        m_stagePtr = glMapBufferRange(GL_PIXEL_UNPACK_BUFFER, 0, static_cast<GLsizeiptr>(totalBytes),
                                      GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT);
        glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
        if (!m_stagePtr) {
            sgct::Log::Warning(std::format("ImageLayer '{}': Could not map pixel buffer, uploading directly",
                m_identifier));
            cancelStagedUpload(false);
            m_stagePboFailed = true;
            return continueStagedUpload();
        }
    }

    const std::size_t chunk = takeUploadBudget(totalBytes - m_stagedOffset);
    if (chunk > 0) {
        std::memcpy(static_cast<unsigned char*>(m_stagePtr) + m_stagedOffset,
                    m_staged.pixels.data() + m_stagedOffset, chunk);
        m_stagedOffset += chunk;
    }
    if (m_stagedOffset < totalBytes)
        return false;

    // Allocated before the buffer is bound: with a bound unpack buffer, glTexImage2D(nullptr)
    // would read from it.
    ensureTexRing(m_staged.width, m_staged.height, m_staged.glInternalFormat, m_staged.glFormat,
                  m_ctx->multiFrame.load());

    // All pixels are in the buffer: the texture copy runs on the GPU without blocking this thread.
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, m_stagePbo);
    const bool intact = glUnmapBuffer(GL_PIXEL_UNPACK_BUFFER) == GL_TRUE;
    m_stagePtr = nullptr;
    if (intact) {
        m_texRingIndex = (m_texRingIndex + 1) % m_texRingSize;
        const GLuint texId = m_texRing[m_texRingIndex];
        glBindTexture(GL_TEXTURE_2D, texId);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, m_staged.width, m_staged.height,
            static_cast<GLenum>(m_staged.glFormat), GL_UNSIGNED_BYTE, nullptr);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    // The driver keeps the storage alive until the pending copy has read it.
    glDeleteBuffers(1, &m_stagePbo);
    m_stagePbo = 0;

    if (!intact) {
        // The mapped contents were lost (e.g. a display mode change): upload the CPU copy instead.
        sgct::Log::Warning(std::format("ImageLayer '{}': Pixel buffer contents lost, uploading directly",
            m_identifier));
        uploadFrameToGPU(m_staged, m_ctx->multiFrame.load());
        m_staging = false;
        return true;
    }

    publishTextureFence();
    renderData.texId = m_texRing[m_texRingIndex];
    renderData.width = m_staged.width;
    renderData.height = m_staged.height;
    m_staging = false;
    return true;
}

void ImageLayer::cancelStagedUpload(bool resetFrame) {
    if (m_stagePbo != 0) {
        // May run off the render thread (destructor): deleted by processPendingGLCleanup().
        std::lock_guard<std::mutex> lock(s_pendingTexDeleteMutex);
        s_pendingBufToDelete.push_back(m_stagePbo);
        m_stagePbo = 0;
    }
    m_stagePtr = nullptr;
    m_stagedOffset = 0;
    if (resetFrame) {
        m_staging = false;
        m_staged = FrameData();
        m_stagePboFailed = false;
    }
}

void ImageLayer::releaseTexRing() {
    if (!m_texRing.empty()) {
        // Thread-safe deferred deletion: actual glDeleteTextures runs in processPendingGLCleanup().
        std::lock_guard<std::mutex> lock(s_pendingTexDeleteMutex);
        for (unsigned int id : m_texRing)
            if (id > 0) s_pendingTexToDelete.push_back(id);
        m_texRing.clear();
    }
    if (m_usingTexRing) { renderData.texId = 0; renderData.width = 0; renderData.height = 0; }
    m_usingTexRing = false;
    m_texRingIndex = 0; m_texWidth = 0; m_texHeight = 0; m_texGLFormat = 0; m_texGLInternalFormat = 0;
}

void ImageLayer::ensureTexRing(int width, int height, unsigned int glInternalFormat, unsigned int glFormat,
                               bool multiFrame) {
    // A still image needs one texture. Only a multi-frame image cycles through a ring, so a ring
    // of one is grown once a second frame arrives.
    if (!m_texRing.empty() && m_texWidth == width && m_texHeight == height
        && m_texGLInternalFormat == glInternalFormat && m_texGLFormat == glFormat
        && (!multiFrame || m_texRingSize > 1)) return;

    releaseTexRing();
    processPendingGLCleanup(); // flush old IDs before allocating new ring

    m_texWidth = width; m_texHeight = height; m_texGLFormat = glFormat; m_texGLInternalFormat = glInternalFormat;

    if (!multiFrame) {
        m_texRingSize = 1;
        m_texRing.assign(1, 0);
        glGenTextures(1, m_texRing.data());
        glBindTexture(GL_TEXTURE_2D, m_texRing[0]);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, static_cast<GLenum>(glInternalFormat),
            width, height, 0, static_cast<GLenum>(glFormat), GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D, 0);
        m_texRingIndex = 0;
        m_usingTexRing = true;
        return;
    }

    int ringSize = kMaxBufferedFrames;
    int gpuMemPercent = ImageSettings::gpuMemoryForImageBuffering();
    if (gpuMemPercent < 1) gpuMemPercent = 1;
    if (gpuMemPercent > 90) gpuMemPercent = 90;

    int pixelSize = (glFormat == GL_RGB || glFormat == GL_BGR) ? 3 : 4;
    size_t frameSizeBytes = static_cast<size_t>(width) * height * pixelSize;

    if (frameSizeBytes > 0) {
        int totalGpuKB = queryTotalGpuMemoryKB();
        if (totalGpuKB > 0) {
            size_t budgetBytes = (static_cast<size_t>(totalGpuKB) * 1024 * gpuMemPercent) / 100;
            int computed = static_cast<int>(budgetBytes / frameSizeBytes);
            // Frames are streamed from the CPU queue one at a time, so a ring larger than the
            // queue gains nothing; the GPU budget only lowers it for very large frames.
            if (computed > kMaxBufferedFrames) computed = kMaxBufferedFrames;
            if (computed < 2) computed = 2;
            ringSize = computed;
            sgct::Log::Info(std::format("ImageLayer: GPU VRAM={:.2f} GB, budget={}% ({:.2f} GB), frame={:.2f} MB -> ring size={}",
                static_cast<double>(totalGpuKB) / (1024.0 * 1024.0), gpuMemPercent,
                static_cast<double>(budgetBytes) / (1024.0 * 1024.0 * 1024.0),
                static_cast<double>(frameSizeBytes) / (1024.0 * 1024.0), ringSize));
        } else {
            sgct::Log::Info(std::format("ImageLayer: Could not query GPU memory, using default ring size of {}", ringSize));
        }
    }

    m_texRingSize = ringSize;
    m_texRing.resize(m_texRingSize, 0);
    glGenTextures(m_texRingSize, m_texRing.data());

    for (int i = 0; i < m_texRingSize; i++) {
        glBindTexture(GL_TEXTURE_2D, m_texRing[i]);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, static_cast<GLenum>(glInternalFormat),
            width, height, 0, static_cast<GLenum>(glFormat), GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glBindTexture(GL_TEXTURE_2D, 0);

    m_texRingIndex = 0;
    m_usingTexRing = true;
}

void ImageLayer::uploadFrameToGPU(const FrameData& frame, bool multiFrame) {
    ensureTexRing(frame.width, frame.height, frame.glInternalFormat, frame.glFormat, multiFrame);

    m_texRingIndex = (m_texRingIndex + 1) % m_texRingSize;
    GLuint texId = m_texRing[m_texRingIndex];

    glBindTexture(GL_TEXTURE_2D, texId);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0,
        frame.width, frame.height,
        static_cast<GLenum>(frame.glFormat), GL_UNSIGNED_BYTE,
        frame.pixels.data());
    glBindTexture(GL_TEXTURE_2D, 0);

    // The LayerView samples from its own context and may otherwise get the frame before the upload.
    publishTextureFence();
    renderData.texId = texId;
    renderData.width = frame.width;
    renderData.height = frame.height;
}
