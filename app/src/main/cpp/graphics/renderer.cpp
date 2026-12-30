#include "graphics.h"
#include <algorithm>
#include <cctype>

namespace mywinlator {

namespace {
/* Compact 5x7 monochrome glyph helper (procedural clean fallback covering ASCII 32..126) */
static uint8_t glyphRow(char ch, int row) {
    unsigned char uc = static_cast<unsigned char>(std::toupper(static_cast<unsigned char>(ch)));
    if (uc == ' ') return 0x00;
    // Key crisp glyphs for window titles & taskbar labels
    switch (uc) {
        case 'A': { static const uint8_t g[7]={0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}; return g[row]; }
        case 'B': { static const uint8_t g[7]={0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}; return g[row]; }
        case 'C': { static const uint8_t g[7]={0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}; return g[row]; }
        case 'D': { static const uint8_t g[7]={0x1C,0x12,0x11,0x11,0x11,0x12,0x1C}; return g[row]; }
        case 'E': { static const uint8_t g[7]={0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}; return g[row]; }
        case 'F': { static const uint8_t g[7]={0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}; return g[row]; }
        case 'G': { static const uint8_t g[7]={0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}; return g[row]; }
        case 'H': { static const uint8_t g[7]={0x11,0x11,0x11,0x1F,0x11,0x11,0x11}; return g[row]; }
        case 'I': { static const uint8_t g[7]={0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}; return g[row]; }
        case 'L': { static const uint8_t g[7]={0x10,0x10,0x10,0x10,0x10,0x10,0x1F}; return g[row]; }
        case 'M': { static const uint8_t g[7]={0x11,0x1B,0x15,0x15,0x11,0x11,0x11}; return g[row]; }
        case 'N': { static const uint8_t g[7]={0x11,0x19,0x15,0x13,0x11,0x11,0x11}; return g[row]; }
        case 'O': { static const uint8_t g[7]={0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}; return g[row]; }
        case 'P': { static const uint8_t g[7]={0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}; return g[row]; }
        case 'R': { static const uint8_t g[7]={0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}; return g[row]; }
        case 'S': { static const uint8_t g[7]={0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}; return g[row]; }
        case 'T': { static const uint8_t g[7]={0x1F,0x04,0x04,0x04,0x04,0x04,0x04}; return g[row]; }
        case 'U': { static const uint8_t g[7]={0x11,0x11,0x11,0x11,0x11,0x11,0x0E}; return g[row]; }
        case 'W': { static const uint8_t g[7]={0x11,0x11,0x11,0x15,0x15,0x1B,0x11}; return g[row]; }
        case 'X': { static const uint8_t g[7]={0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}; return g[row]; }
        case 'Y': { static const uint8_t g[7]={0x11,0x11,0x0A,0x04,0x04,0x04,0x04}; return g[row]; }
        case '0': { static const uint8_t g[7]={0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}; return g[row]; }
        case '1': { static const uint8_t g[7]={0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}; return g[row]; }
        case '-': { static const uint8_t g[7]={0x00,0x00,0x00,0x1F,0x00,0x00,0x00}; return g[row]; }
        case ':': { static const uint8_t g[7]={0x00,0x04,0x00,0x00,0x00,0x04,0x00}; return g[row]; }
        default: {
            // Simple consistent bordered dot matrix box for remaining printable ASCII
            static const uint8_t box[7] = {0x1F,0x11,0x11,0x11,0x11,0x11,0x1F};
            return (uc >= 33 && uc <= 126) ? box[row] : 0x00;
        }
    }
}
} // namespace

bool SoftwareRenderer::initialize(int width, int height, GraphicsBackend requestedBackend) {
    if (width <= 0 || height <= 0) return false;
    resize(width, height);

    if (requestedBackend == GraphicsBackend::VulkanOptional) {
        activeBackend_ = GraphicsBackend::Software;
        backendStatus_ = "Vulkan unavailable in V1 build -> Software Rasterizer Fallback (ARGB_8888)";
    } else {
        activeBackend_ = GraphicsBackend::Software;
        backendStatus_ = "Software Rasterizer Active (ARGB_8888)";
    }
    return true;
}

void SoftwareRenderer::resize(int width, int height) {
    width_ = std::max(1, width);
    height_ = std::max(1, height);
    framebuffer_.assign(static_cast<size_t>(width_) * static_cast<size_t>(height_), 0xFF0A1120u);
}

void SoftwareRenderer::clear(uint32_t argb) {
    std::fill(framebuffer_.begin(), framebuffer_.end(), argb);
}

void SoftwareRenderer::setPixel(int x, int y, uint32_t argb) {
    if (x < 0 || y < 0 || x >= width_ || y >= height_) return;
    framebuffer_[static_cast<size_t>(y) * static_cast<size_t>(width_) + static_cast<size_t>(x)] = argb;
}

uint32_t SoftwareRenderer::getPixel(int x, int y) const {
    if (x < 0 || y < 0 || x >= width_ || y >= height_) return 0;
    return framebuffer_[static_cast<size_t>(y) * static_cast<size_t>(width_) + static_cast<size_t>(x)];
}

void SoftwareRenderer::blendPixel(int x, int y, uint32_t argb) {
    if (x < 0 || y < 0 || x >= width_ || y >= height_) return;
    uint32_t sa = (argb >> 24) & 0xFFu;
    if (sa == 0) return;
    if (sa == 255) {
        setPixel(x, y, argb);
        return;
    }

    size_t idx = static_cast<size_t>(y) * static_cast<size_t>(width_) + static_cast<size_t>(x);
    uint32_t dst = framebuffer_[idx];

    uint32_t sr = (argb >> 16) & 0xFFu;
    uint32_t sg = (argb >> 8) & 0xFFu;
    uint32_t sb = argb & 0xFFu;

    uint32_t dr = (dst >> 16) & 0xFFu;
    uint32_t dg = (dst >> 8) & 0xFFu;
    uint32_t db = dst & 0xFFu;
    uint32_t inv = 255u - sa;

    uint32_t rr = (sr * sa + dr * inv) / 255u;
    uint32_t rg = (sg * sa + dg * inv) / 255u;
    uint32_t rb = (sb * sa + db * inv) / 255u;
    framebuffer_[idx] = 0xFF000000u | (rr << 16) | (rg << 8) | rb;
}

void SoftwareRenderer::fillRect(int x, int y, int w, int h, uint32_t argb) {
    int x0 = std::max(0, x);
    int y0 = std::max(0, y);
    int x1 = std::min(width_, x + w);
    int y1 = std::min(height_, y + h);
    for (int py = y0; py < y1; ++py) {
        uint32_t* row = framebuffer_.data() + static_cast<size_t>(py) * static_cast<size_t>(width_);
        for (int px = x0; px < x1; ++px) {
            row[px] = argb;
        }
    }
}

void SoftwareRenderer::fillRectAlpha(int x, int y, int w, int h, uint32_t argb) {
    int x0 = std::max(0, x);
    int y0 = std::max(0, y);
    int x1 = std::min(width_, x + w);
    int y1 = std::min(height_, y + h);
    for (int py = y0; py < y1; ++py) {
        for (int px = x0; px < x1; ++px) {
            blendPixel(px, py, argb);
        }
    }
}

void SoftwareRenderer::drawRectBorder(int x, int y, int w, int h, uint32_t argb) {
    fillRect(x, y, w, 1, argb);
    fillRect(x, y + h - 1, w, 1, argb);
    fillRect(x, y, 1, h, argb);
    fillRect(x + w - 1, y, 1, h, argb);
}

int SoftwareRenderer::drawChar(int x, int y, char c, uint32_t argb, int scale) {
    int s = std::max(1, scale);
    for (int r = 0; r < 7; ++r) {
        uint8_t bits = glyphRow(c, r);
        for (int col = 0; col < 5; ++col) {
            if (bits & (1u << (4 - col))) {
                fillRect(x + col * s, y + r * s, s, s, argb);
            }
        }
    }
    return 6 * s;
}

int SoftwareRenderer::drawText(int x, int y, const std::string& text, uint32_t argb, int scale) {
    int cursor = x;
    for (char c : text) {
        cursor += drawChar(cursor, y, c, argb, scale);
    }
    return cursor - x;
}

void SoftwareRenderer::drawCursor(int x, int y) {
    // Clean arrow pointer with dark outline and white fill
    static const int arrowRows = 12;
    for (int r = 0; r < arrowRows; ++r) {
        int span = (r < 8) ? (r + 1) : std::max(1, 10 - r);
        for (int c = 0; c < span; ++c) {
            uint32_t col = (c == 0 || c == span - 1 || r == arrowRows - 1) ? 0xFF000000u : 0xFFFFFFFFu;
            setPixel(x + c, y + r, col);
        }
    }
}

void SoftwareRenderer::drawDesktopFrame(const WindowManager& wm, int pointerX, int pointerY) {
    // Windows 11-inspired dark blue gradient background
    for (int y = 0; y < height_; ++y) {
        uint8_t b = static_cast<uint8_t>(26 + (y * 42) / std::max(1, height_));
        uint8_t g = static_cast<uint8_t>(16 + (y * 20) / std::max(1, height_));
        uint8_t r = static_cast<uint8_t>(8 + (y * 8) / std::max(1, height_));
        uint32_t color = 0xFF000000u | (r << 16) | (g << 8) | b;
        uint32_t* row = framebuffer_.data() + static_cast<size_t>(y) * static_cast<size_t>(width_);
        std::fill(row, row + width_, color);
    }

    // Draw windows in Z-order (vector order = bottom to top)
    for (const auto& w : wm.windows()) {
        if (w.state == WindowState::Minimized || w.state == WindowState::Closed) continue;
        int wx = (w.state == WindowState::Maximized) ? 0 : w.x;
        int wy = (w.state == WindowState::Maximized) ? 0 : w.y;
        int ww = (w.state == WindowState::Maximized) ? width_ : w.width;
        int wh = (w.state == WindowState::Maximized) ? std::max(40, height_ - 44) : w.height;

        // Alpha-blended drop shadow
        fillRectAlpha(wx + 6, wy + 6, ww, wh, 0x80000000u);
        // Body + border
        fillRect(wx, wy, ww, wh, w.bgColorArgb);
        drawRectBorder(wx, wy, ww, wh, 0xFF2B4C7Eu);
        // Titlebar + title text
        fillRect(wx, wy, ww, 30, w.accentColorArgb);
        drawText(wx + 10, wy + 10, w.title, 0xFFFFFFFFu, 1);

        // Close/Max/Min buttons on top-right
        if (ww > 90) {
            fillRect(wx + ww - 28, wy + 4, 22, 22, 0xFFD94646u);
            drawText(wx + ww - 20, wy + 11, "X", 0xFFFFFFFFu, 1);
            fillRect(wx + ww - 54, wy + 4, 22, 22, 0xFF0057B8u);
            drawText(wx + ww - 46, wy + 11, "O", 0xFFFFFFFFu, 1);
            fillRect(wx + ww - 80, wy + 4, 22, 22, 0xFF0057B8u);
            drawText(wx + ww - 72, wy + 11, "-", 0xFFFFFFFFu, 1);
        }
    }

    // Translucent taskbar at bottom
    int taskbarH = std::min(44, height_);
    fillRectAlpha(0, height_ - taskbarH, width_, taskbarH, 0xDD0C121Eu);
    // Start button
    fillRect(10, height_ - taskbarH + 6, 72, taskbarH - 12, 0xFF0A84FFu);
    drawText(22, height_ - taskbarH + 17, "START", 0xFFFFFFFFu, 1);

    // Mouse cursor rendered last (always on top)
    drawCursor(pointerX, pointerY);
}

void SoftwareRenderer::convertToRGBA8888(std::vector<uint32_t>& out) const {
    out.resize(framebuffer_.size());
    for (size_t i = 0; i < framebuffer_.size(); ++i) {
        uint32_t argb = framebuffer_[i];
        uint32_t a = (argb >> 24) & 0xFFu;
        uint32_t r = (argb >> 16) & 0xFFu;
        uint32_t g = (argb >> 8) & 0xFFu;
        uint32_t b = argb & 0xFFu;
        out[i] = (a << 24) | (b << 16) | (g << 8) | r;
    }
}

void SoftwareRenderer::convertToRGB565(std::vector<uint16_t>& out) const {
    out.resize(framebuffer_.size());
    for (size_t i = 0; i < framebuffer_.size(); ++i) {
        uint32_t argb = framebuffer_[i];
        uint16_t r = static_cast<uint16_t>(((argb >> 16) & 0xFFu) >> 3);
        uint16_t g = static_cast<uint16_t>(((argb >> 8) & 0xFFu) >> 2);
        uint16_t b = static_cast<uint16_t>((argb & 0xFFu) >> 3);
        out[i] = static_cast<uint16_t>((r << 11) | (g << 5) | b);
    }
}

} // namespace mywinlator
