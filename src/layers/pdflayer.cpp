/*
 * SPDX-FileCopyrightText:
 * 2024-2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "pdflayer.h"
#include <presentationsettings.h>
#include <sgct/sgct.h>
#include <sgct/opengl.h>
#include <cpp/poppler-page.h>
#include <cpp/poppler-page-renderer.h>
#include <memory>

auto loadPageAsync = [](PdfLayer::PdfData& data) {
    data.threadRunning = true;

    const std::unique_ptr<poppler::page> p(data.document->create_page(data.page - 1));
    if (!p) {
        sgct::Log::Error(std::format("PDF creation of page {} in {} failed.", data.page, data.filepath));
        data.threadDone = true;
        return;
    }

    poppler::page_renderer pr;
    pr.set_render_hint(poppler::page_renderer::antialiasing, true);
    pr.set_render_hint(poppler::page_renderer::text_antialiasing, true);

    *data.img = pr.render_page(p.get(), data.dpi, data.dpi);
    if (data.img->is_valid())
        data.pageDone = true;
    else
        sgct::Log::Error(std::format("PDF rendering of page {} in {} failed.", data.page, data.filepath));

    data.threadDone = true;
};

PdfDocumentManager* PdfDocumentManager::_instance = nullptr;

PdfDocumentManager::PdfDocumentManager() {}

PdfDocumentManager::~PdfDocumentManager() {
    delete _instance;
    _instance = nullptr;
}

PdfDocumentManager& PdfDocumentManager::instance() {
    if (!_instance) {
        _instance = new PdfDocumentManager();
    }
    return *_instance;
}

poppler::document* PdfDocumentManager::getDocument(std::string filepath) {
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_documents.find(filepath);

    if (it == m_documents.end()) {
        // Not found, let's load it.
        poppler::document* docPtr = poppler::document::load_from_file(filepath);

        if (docPtr == nullptr) {
            return nullptr;
        }
        else {
            // Loaded OK,let's store and return it
            PDFDocument newDoc;
            newDoc.retrievals = 1;
            newDoc.document = docPtr;
            it = m_documents.insert(std::make_pair(filepath, newDoc)).first;
            return it->second.document;
        }
    }
    else {
        // Found it, let's return it after we have marked another retrieval
        it->second.retrievals += 1;
        return it->second.document;
    }
}

void PdfDocumentManager::trashDocument(std::string filepath) {
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_documents.find(filepath);
    if (it != m_documents.end()) {
        it->second.retrievals -= 1;
        if (it->second.retrievals == 0) {
            delete it->second.document;
            m_documents.erase(it);
        }
    }
}

PdfLayer::PdfLayer() {
    setType(BaseLayer::LayerType::PDF);
    setNumPages(1);
    setPage(1);
    m_pdfData.dpi = PresentationSettings::pdfDpi();
    renderData.flipY = true;
}

PdfLayer::~PdfLayer() {
    cleanup();
}

void PdfLayer::closeSlowParts() {
    // Ends when the page it draws is done.
    if (m_pdfData.trd) {
        m_pdfData.trd->join();
        m_pdfData.trd.reset();
    }
}

void PdfLayer::cleanup() {
    closeSlowParts();

    if (renderData.texId > 0) {
        glDeleteTextures(1, &renderData.texId);
        renderData.texId = 0;
    }
    if (m_pdfData.document != nullptr) {
        PdfDocumentManager::instance().trashDocument(m_pdfData.filepath);
        m_pdfData.document = nullptr;
    }
}

void PdfLayer::initialize() {
    loadDocument(filepath());
    m_hasInitialized = true;
}

void PdfLayer::update(bool updateRendering) {
    std::lock_guard<std::mutex> lock(m_updateMutex);

    if(updateRendering || !ready())
        handleAsyncPageRender();

    if (m_pdfData.threadRunning)
        return;

    bool loadDoc = false;
    if (m_pdfData.document == nullptr) {
        loadDoc = true;
    }
    else if (m_pdfData.filepath != filepath()) {
        if (m_pdfData.document != nullptr) {
            PdfDocumentManager::instance().trashDocument(m_pdfData.filepath);
            m_pdfData.document = nullptr;
        }
        loadDoc = true;
    }

    // A file that could not be opened (missing, for example) is tried again now and then only.
    if (loadDoc && loadFailed() && m_pdfData.filepath == filepath()
        && std::chrono::steady_clock::now() - m_lastLoadTry < std::chrono::seconds(2))
        return;

    bool loadPage = false;
    if (loadDoc) {
        loadPage = loadDocument(filepath());
    }
    else if(m_pdfData.page != page()){
        loadPage = true;
    }

    if ((updateRendering || !ready()) && loadPage && page() > 0) {
        m_pdfData.page = page();
        m_pdfData.textureReady = false;
        sgct::Log::Info(std::format("Loading page {} in {} asynchronously.", m_pdfData.page, m_pdfData.filepath));
        m_pdfData.threadRunning = true;
        m_pdfData.trd = std::make_unique<std::thread>([this] {
            try {
                loadPageAsync(m_pdfData);
            } catch (const std::exception &e) {
                sgct::Log::Error(std::format("PDF page {} in {}: {}", m_pdfData.page, m_pdfData.filepath, e.what()));
                m_pdfData.threadDone = true;
            }
        });
    }
}

bool PdfLayer::ready() const {
    // The last page upload may still be finishing when the source changes.
    return m_pdfData.textureReady && m_pdfData.page == page() && m_pdfData.filepath == filepath();
}

bool PdfLayer::hasTexture() const {
    return true;
}

int PdfLayer::page() const {
    return m_page;
}

void PdfLayer::setPage(int p) {
    if (p < 1) {
        m_page = 1;
    }
    else if (p >= numPages()) {
        m_page = numPages();
    }
    else {
        m_page = p;
    }
    setNeedSync();
}

int PdfLayer::numPages() const {
    return m_numPages;
}

void PdfLayer::setNumPages(int np) {
    if (m_page > np) {
        sgct::Log::Info("Page number out of page count, resetting to first page");
        m_page = 1;
    }

    m_numPages = np;
    setNeedSync();
}

int PdfLayer::pagesInFile(const std::string& filepath) {
    const poppler::document* document = PdfDocumentManager::instance().getDocument(filepath);
    if (!document)
        return 0;
    const int pages = document->is_locked() ? -1 : document->pages();
    PdfDocumentManager::instance().trashDocument(filepath);
    return pages;
}

void PdfLayer::encodeTypeCore(std::vector<std::byte>& data) {
    sgct::serializeObject(data, m_page);
}

void PdfLayer::decodeTypeCore(const std::vector<std::byte>& data, unsigned int& pos) {
    sgct::deserializeObject(data, pos, m_page);
}

bool PdfLayer::loadDocument(std::string filepath) {
    m_pdfData.textureReady = false;
    const bool failedBefore = loadFailed() && loadStatusPath() == filepath;
    m_lastLoadTry = std::chrono::steady_clock::now();
    m_pdfData.filepath = filepath;
    if (!m_pdfData.filepath.empty()) {
        m_pdfData.document = PdfDocumentManager::instance().getDocument(m_pdfData.filepath);
    }

    if (m_pdfData.document == nullptr) {
        if (!failedBefore)
            sgct::Log::Error(std::format("Loading error: PDF {} failed", filepath));
        setLoadError(filepath, "could not load PDF");
    }
    else if (m_pdfData.document->is_locked()) {
        if (!failedBefore)
            sgct::Log::Error(std::format("Loading error: PDF {} is encrypted.", filepath));
        setLoadError(filepath, "PDF is encrypted");
        // Its pages cannot be read, and trying to would crash.
        PdfDocumentManager::instance().trashDocument(filepath);
        m_pdfData.document = nullptr;
    }
    else { //Success
        clearLoadError();
        setNumPages(m_pdfData.document->pages());
        return true;
    }

    return false;
}

void PdfLayer::handleAsyncPageRender() {
    if (m_pdfData.threadRunning) {
        if (m_pdfData.pageDone && !m_pdfData.uploadDone) {
            // The pixels go through a buffer that another thread fills.
            const poppler::image &img = *m_pdfData.img;
            if (!m_pdfData.copy.started()
                && m_pdfData.copy.start(img.const_data(), static_cast<std::size_t>(img.bytes_per_row()) * img.height(), m_pdfData.img))
                return;
            const bool buffered = m_pdfData.copy.started();
            if (buffered && !m_pdfData.copy.copied())
                return;
            if (buffered && !m_pdfData.copy.bind()) {
                m_pdfData.copy.finish();
                return; // once more
            }
            const char *pixels = buffered ? nullptr : img.const_data();
            if (renderData.texId == 0 || renderData.width != img.width() || renderData.height != img.height()) {
                if (renderData.texId > 0)
                    glDeleteTextures(1, &renderData.texId);

                createPageAsTexture(renderData.texId, img.width(), img.height(), img.format(), pixels);
                renderData.width = img.width();
                renderData.height = img.height();
            }
            else {
                loadPageAsTexture(renderData.texId, img.width(), img.height(), img.format(), pixels);
            }
            if (buffered)
                m_pdfData.copy.finish();
            publishTextureFence();
            sgct::Log::Info(std::format("Page {} in {} loaded with width {} and height {}.", m_pdfData.page, m_pdfData.filepath, renderData.width, renderData.height));
            // The texture has the page now: do not keep a second copy of every page shown.
            m_pdfData.img = std::make_shared<poppler::image>();
            m_pdfData.textureReady = true;
            m_pdfData.uploadDone = true;
        }
        else if (m_pdfData.threadDone) {
            m_pdfData.threadRunning = false;
            m_pdfData.pageDone = false;
            m_pdfData.uploadDone = false;
            m_pdfData.threadDone = false;
            m_pdfData.trd->join();
            m_pdfData.trd.reset();
        }
    }
}

void PdfLayer::loadPageAsTexture(unsigned int TextureID, unsigned int width, unsigned int height, poppler::image::format_enum format, const char* data) {
    // Bind the texture and PBO
    glBindTexture(GL_TEXTURE_2D, TextureID);

    switch (format) {
    case poppler::image::format_enum::format_argb32:
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, data);
        break;
    case poppler::image::format_enum::format_bgr24:
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_BGR, GL_UNSIGNED_BYTE, data);
        break;
    case poppler::image::format_enum::format_gray8:
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RED, GL_UNSIGNED_BYTE, data);
        break;
    case poppler::image::format_enum::format_mono:
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RED, GL_UNSIGNED_BYTE, data);
        break;
    case poppler::image::format_enum::format_rgb24:
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, data);
        break;
    case poppler::image::format_enum::format_invalid:
    default:
        break;
    }

    glBindTexture(GL_TEXTURE_2D, 0);
}

void PdfLayer::createPageAsTexture(unsigned int& id, int width, int height, poppler::image::format_enum format, const char* data) {
    glGenTextures(1, &id);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    glBindTexture(GL_TEXTURE_2D, id);

    switch (format) {
    case poppler::image::format_enum::format_argb32:
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, data);
        break;
    case poppler::image::format_enum::format_bgr24:
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, width, height, 0, GL_BGR, GL_UNSIGNED_BYTE, data);
        break;
    case poppler::image::format_enum::format_gray8:
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RED, width, height, 0, GL_RED, GL_UNSIGNED_BYTE, data);
        break;
    case poppler::image::format_enum::format_mono:
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RED, width, height, 0, GL_RED, GL_UNSIGNED_BYTE, data);
        break;
    case poppler::image::format_enum::format_rgb24:
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, width, height, 0, GL_RGB, GL_UNSIGNED_BYTE, data);
        break;
    case poppler::image::format_enum::format_invalid:
    default:
        break;
    }

    // Disable mipmaps
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glBindTexture(GL_TEXTURE_2D, 0);
}
