/*
 * SPDX-FileCopyrightText:
 * 2026 Erik Sunden <eriksunden85@gmail.com>
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "textlayer.h"
#include "application.h"
#include "utils/glyphfont.h"
#include <sgct/opengl.h>
#include <sgct/sgct.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <algorithm>

namespace {
// The values are synced and stored in the settings. Scoped, as BaseLayer has a Left and a Right too.
enum class TextAlign { Left = 0, Center = 1, Right = 2 };
}

static std::vector<std::string> split(std::string str, char delimiter) {
    std::stringstream ss(std::move(str));
    std::string part;

    std::vector<std::string> tmpVec;
    while (getline(ss, part, delimiter)) {
        tmpVec.push_back(part);
    }

    return tmpVec;
}

TextLayer::TextLayer() {
#ifdef TEXT_LAYER
    setType(BaseLayer::LayerType::TEXT);
#endif
    m_textIsChanged = false;
    m_text = "";
    m_fontName = "";
    m_fontPath = "";
    m_fontSize = 64;
    m_alignment = static_cast<int>(TextAlign::Center);
    m_colorHex = "#FFFFFF";
    m_color = glm::vec4{ 1.f, 1.f, 1.f, 1.f };
    renderData.width = 1280;
    renderData.height = 720;
    setGridMode(BaseLayer::GridMode::Plane);
    setStereoMode(BaseLayer::StereoMode::No_2D);
}

TextLayer::~TextLayer() {
    cleanup();
}

void TextLayer::cleanup() {
    if (m_data.fboCreated) {
        glDeleteFramebuffers(1, &m_data.fboId);
        glDeleteTextures(1, &renderData.texId);
        m_data.fboId = 0;
        renderData.texId = 0;
        m_data.fboCreated = false;
    }
}

void TextLayer::initialize() {
    // Overwrite in derived class
}

void TextLayer::initializeGL() {
    checkNeededFboResize();
}

void TextLayer::update(bool updateRendering) {
    if (!m_data.initializedGL) {
        initializeGL();
    }

    if (updateRendering) {
        updateFrame();
    }
}

void TextLayer::updateFrame() {
    checkNeededFboResize();

    // If new text and rendered text is the same, we do not need to update
    const bool dirty = m_renderDirty.exchange(false);
    std::unique_lock lock(m_textMutex);
    if (!dirty && m_text == m_data.text) {
        return;
    }
    m_data.text = m_text;
    const std::string fontName = m_fontName;
    const std::string fontPath = m_fontPath;
    const int fontSize = m_fontSize;
    const TextAlign alignment = static_cast<TextAlign>(m_alignment);
    const glm::vec4 color = m_color;
    const bool backgroundEnabled = m_backgroundEnabled;
    const glm::vec4 backgroundColor = m_backgroundColor;
    lock.unlock();

    if (fontName.empty()) {
        sgct::Log::Warning("TextLayer: Font name is empty.");
        return;
    }
    if (fontPath.empty()) {
        sgct::Log::Warning(std::format("TextLayer: Font path is empty for font {}", fontName));
        return;
    }
    std::lock_guard fontLock(GlyphFont::mutex());
    GlyphFont* font = GlyphFont::get(fontPath, fontSize);
    if (font == nullptr)
        return;

    glBindFramebuffer(GL_FRAMEBUFFER, m_data.fboId);

    GLint viewport[4];
    glGetIntegerv(GL_VIEWPORT, viewport);
    glViewport(0, 0, m_data.fboWidth, m_data.fboHeight);
    if (backgroundEnabled)
        glClearColor(backgroundColor.x, backgroundColor.y, backgroundColor.z, 1.f);
    else
        glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    std::vector<std::u32string> lines;
    for (const std::string& line : split(m_data.text, '\n'))
        lines.push_back(GlyphFont::toCodePoints(line));
    glm::vec2 res = glm::vec2(m_data.fboWidth, m_data.fboHeight);
    const float h = font->height() * 1.59f;
    if (m_fitToTexture) {
        float longest = 1.f;
        for (const auto& line : lines)
            longest = std::max(longest, font->lineWidth(line));
        const float blockHeight = std::max(1.f, h * static_cast<float>(lines.size()));
        const float scale = std::min({ 1.f, res.x * 0.8f / longest, res.y * 0.8f / blockHeight });
        res /= scale;
    }
    const glm::mat4 orthoMatrix = glm::ortho(0.f, res.x, 0.f, res.y);
    const float offsetY = m_centerVertically ? (res.y + h * (static_cast<float>(lines.size()) - 1.f) - font->height()) / 2.f
                                             : h * lines.size();
    const float marginX = res.x / 7.f;
    for (size_t i = 0; i < lines.size(); i++) {
        glm::vec2 pos(marginX, offsetY - h * i);
        if (alignment == TextAlign::Center)
            pos.x = (res.x / 2) - (font->lineWidth(lines[i]) / 2.f);
        else if (alignment == TextAlign::Right)
            pos.x = res.x - font->lineWidth(lines[i]);
        font->drawLine(lines[i], pos, orthoMatrix, color);
    }

    glDisable(GL_BLEND);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    publishTextureFence();
}

bool TextLayer::ready() const {
    std::lock_guard lock(m_textMutex);
    return m_data.fboCreated && !m_text.empty();
}

bool TextLayer::hasTexture() const {
    return true;
}

bool TextLayer::hasText() const {
    return text() != "";
}

std::string TextLayer::text() const {
    std::lock_guard lock(m_textMutex);
    return m_text;
}

void TextLayer::setText(std::string t) {
    std::lock_guard lock(m_textMutex);
    m_text = std::move(t);
    m_textIsChanged = true;
}

std::string TextLayer::fontName() const {
    std::lock_guard lock(m_textMutex);
    return m_fontName;
}

void TextLayer::setFont(std::string name) {
    // The application is gone while the last subtitle events arrive at shutdown.
    std::string path;
    if (Application::isCreated() && Application::instance().getFontPath(name, path)) {
        {
            std::lock_guard lock(m_textMutex);
            m_fontName = std::move(name);
            m_fontPath = std::move(path);
        }
        m_renderDirty = true;
        setNeedSync();
    }
}

int TextLayer::fontSize() const {
    return m_fontSize;
}

void TextLayer::setFontSize(int s) {
    m_fontSize = s;
    m_renderDirty = true;
    setNeedSync();
}

int TextLayer::alignment() const {
    return m_alignment;
}

std::string TextLayer::alignmentStr() const {
    switch (static_cast<TextAlign>(m_alignment)) {
    case TextAlign::Left:
        return "left";
    case TextAlign::Right:
        return "right";
    default:
        return "center";
    }
}

void TextLayer::setAlignment(int a) {
    m_alignment = a;
    m_renderDirty = true;
    setNeedSync();
}

void TextLayer::setAlignmentFromStr(const std::string& str) {
    std::string strToLower = str;
    std::transform(strToLower.begin(), strToLower.end(), strToLower.begin(),
        [](unsigned char c) { return static_cast<unsigned char>(std::tolower(c)); });
    if (strToLower == "left") {
        setAlignment(static_cast<int>(TextAlign::Left));
    }
    else if(strToLower == "right"){
        setAlignment(static_cast<int>(TextAlign::Right));
    }
    else { // center
        setAlignment(static_cast<int>(TextAlign::Center));
    }
}

float TextLayer::colorR() const {
    return m_color.x;
}

float TextLayer::colorG() const {
    return m_color.y;
}

float TextLayer::colorB() const {
    return m_color.z;
}

std::string TextLayer::colorHex() const {
    std::lock_guard lock(m_textMutex);
    return m_colorHex;
}

void TextLayer::setColor(std::string hex, float r, float g, float b) {
    {
        std::lock_guard lock(m_textMutex);
        m_colorHex = std::move(hex);
        m_color.x = r;
        m_color.y = g;
        m_color.z = b;
    }
    m_renderDirty = true;
    setNeedSync();
}

bool TextLayer::backgroundEnabled() const {
    return m_backgroundEnabled;
}

std::string TextLayer::backgroundColorHex() const {
    std::lock_guard lock(m_textMutex);
    return m_backgroundColorHex;
}

void TextLayer::setBackground(bool enabled, std::string hex, float r, float g, float b) {
    {
        std::lock_guard lock(m_textMutex);
        if (m_backgroundEnabled == enabled && m_backgroundColorHex == hex)
            return;
        m_backgroundEnabled = enabled;
        m_backgroundColorHex = std::move(hex);
        m_backgroundColor = glm::vec4{ r, g, b, 1.f };
    }
    m_renderDirty = true;
    setNeedSync();
}

void TextLayer::setCenterVertically(bool center) {
    if (m_centerVertically != center) {
        m_centerVertically = center;
        m_renderDirty = true;
    }
}

void TextLayer::setTextureSize(int w, int h) {
    renderData.width = w;
    renderData.height = h;
    setNeedSync();
}

void TextLayer::setFitToTexture(bool fit) {
    if (m_fitToTexture != fit) {
        m_fitToTexture = fit;
        m_renderDirty = true;
    }
}

void TextLayer::encodeTypeCore(std::vector<std::byte>&) {
    // Only part of a full packet, which can be the first one a node gets: encodeTypeAlways(),
    // which follows, must include the text even when it has not changed.
    std::lock_guard lock(m_textMutex);
    m_textIsChanged = true;
}

void TextLayer::encodeTypeAlways(std::vector<std::byte>& data) {
    std::lock_guard lock(m_textMutex);
    sgct::serializeObject(data, m_textIsChanged);
    if (m_textIsChanged) {
        sgct::serializeObject(data, m_text);
        m_textIsChanged = false;
    }
}

void TextLayer::decodeTypeAlways(const std::vector<std::byte>& data, unsigned int& pos) {
    std::lock_guard lock(m_textMutex);
    sgct::deserializeObject(data, pos, m_textIsChanged);
    if (m_textIsChanged) {
        sgct::deserializeObject(data, pos, m_text);
        m_textIsChanged = false;
    }
}

void TextLayer::encodeTypeProperties(std::vector<std::byte>& data) {
    std::lock_guard lock(m_textMutex);
    sgct::serializeObject(data, m_fontName);
    sgct::serializeObject(data, m_fontPath);
    sgct::serializeObject(data, m_fontSize);
    sgct::serializeObject(data, m_alignment);
    sgct::serializeObject(data, m_color.x);
    sgct::serializeObject(data, m_color.y);
    sgct::serializeObject(data, m_color.z);
    sgct::serializeObject(data, renderData.width);
    sgct::serializeObject(data, renderData.height);
    sgct::serializeObject(data, m_backgroundEnabled);
    sgct::serializeObject(data, m_backgroundColor.x);
    sgct::serializeObject(data, m_backgroundColor.y);
    sgct::serializeObject(data, m_backgroundColor.z);
}

void TextLayer::decodeTypeProperties(const std::vector<std::byte>& data, unsigned int& pos) {
    std::lock_guard lock(m_textMutex);
    sgct::deserializeObject(data, pos, m_fontName);
    sgct::deserializeObject(data, pos, m_fontPath);
    sgct::deserializeObject(data, pos, m_fontSize);
    sgct::deserializeObject(data, pos, m_alignment);
    sgct::deserializeObject(data, pos, m_color.x);
    sgct::deserializeObject(data, pos, m_color.y);
    sgct::deserializeObject(data, pos, m_color.z);
    sgct::deserializeObject(data, pos, renderData.width);
    sgct::deserializeObject(data, pos, renderData.height);
    sgct::deserializeObject(data, pos, m_backgroundEnabled);
    sgct::deserializeObject(data, pos, m_backgroundColor.x);
    sgct::deserializeObject(data, pos, m_backgroundColor.y);
    sgct::deserializeObject(data, pos, m_backgroundColor.z);
    m_renderDirty = true;
}

void TextLayer::releaseGraphics() {
    BaseLayer::releaseGraphics();
    cleanup();
    // Makes checkNeededFboResize() create them again, and draw the text.
    m_data.fboWidth = 0;
    m_data.fboHeight = 0;
}

void TextLayer::checkNeededFboResize() {
    if (m_data.fboWidth == renderData.width && m_data.fboHeight == renderData.height)
        return;

    int maxTexSize;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTexSize);
    if (renderData.width <= 0 || renderData.height <= 0 || renderData.width > maxTexSize || renderData.height > maxTexSize)
        return;

    sgct::Log::Info(std::format("New FBO width:{} and height:{}", renderData.width, renderData.height));

    createFBO(renderData.width, renderData.height);
}

void TextLayer::createFBO(int width, int height) {
    if (m_data.fboCreated) {
        glDeleteFramebuffers(1, &m_data.fboId);
        glDeleteTextures(1, &renderData.texId);
    }

    m_data.fboWidth = width;
    m_data.fboHeight = height;
    m_renderDirty = true; // the new texture is empty

    glGenFramebuffers(1, &m_data.fboId);
    glBindFramebuffer(GL_FRAMEBUFFER, m_data.fboId);

    generateTexture(renderData.texId, width, height);

    glFramebufferTexture2D(
        GL_FRAMEBUFFER,
        GL_COLOR_ATTACHMENT0,
        GL_TEXTURE_2D,
        renderData.texId,
        0);

    m_data.fboCreated = true;

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void TextLayer::generateTexture(unsigned int& id, int width, int height) {
    glGenTextures(1, &id);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    glBindTexture(GL_TEXTURE_2D, id);

    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width, height, 0, GL_RGBA, GL_FLOAT, nullptr);

    // Disable mipmaps
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);

    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}
