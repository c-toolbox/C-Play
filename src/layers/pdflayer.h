/*
 * SPDX-FileCopyrightText:
 * 2024-2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef PDFLAYER_H
#define PDFLAYER_H

#include <layers/baselayer.h>
#include <utils/pixelbuffercopy.h>
#include <chrono>
#include <cpp/poppler-document.h>
#include <cpp/poppler-image.h>
#include <map>
#include <mutex>

class PdfDocumentManager {
public:
    PdfDocumentManager();
    ~PdfDocumentManager();

    static PdfDocumentManager& instance();
    poppler::document* getDocument(std::string filepath);
    void trashDocument(std::string filepath);

private:
    struct PDFDocument {
        int retrievals = 0;
        poppler::document* document = nullptr;
    };

    static PdfDocumentManager* _instance;
    // Layers are added on the GUI thread and cleaned up on the render thread.
    std::mutex m_mutex;
    std::map<std::string, PDFDocument> m_documents;
};

class PdfLayer : public BaseLayer {
public:
    struct PdfData {
        std::string filepath = "";
        poppler::document* document = nullptr;
        int page = 0;
        double dpi = 72.0;
        std::shared_ptr<poppler::image> img = std::make_shared<poppler::image>(); // read by copy
        PixelBufferCopy copy;
        std::unique_ptr<std::thread> trd;
        std::atomic_bool threadRunning = false;
        std::atomic_bool pageDone = false;
        std::atomic_bool uploadDone = false;
        std::atomic_bool threadDone = false;
        std::atomic_bool textureReady = false;
    };

    PdfLayer();
    ~PdfLayer();

    void cleanup() override;
    bool closesSlowly() const override { return m_pdfData.trd != nullptr; }
    void closeSlowParts() override;
    void initialize();
    void update(bool updateRendering = true);
    bool ready() const;
    bool hasTexture() const override;

    int page() const;
    void setPage(int p);

    int numPages() const;
    void setNumPages(int np);

    // Pages in a PDF file: 0 when it could not be read, -1 when it needs a password.
    static int pagesInFile(const std::string& filepath);

    void encodeTypeCore(std::vector<std::byte>&);
    void decodeTypeCore(const std::vector<std::byte>&, unsigned int&);

private:
    int m_page = 1;
    int m_numPages = 1;
    PdfData m_pdfData;
    std::chrono::steady_clock::time_point m_lastLoadTry;

    bool loadDocument(std::string filepath);
    void handleAsyncPageRender();
    void loadPageAsTexture(unsigned int TextureID, unsigned int width, unsigned int height, poppler::image::format_enum format, const char* data);
    void createPageAsTexture(unsigned int& id, int width, int height, poppler::image::format_enum format, const char* data = nullptr);
};

#endif // PDFLAYER_H