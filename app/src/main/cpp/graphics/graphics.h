#ifndef MYWINLATOR_GRAPHICS_H
#define MYWINLATOR_GRAPHICS_H

#include <cstdint>
#include <string>
#include <vector>

namespace mywinlator {

enum class GraphicsBackend {
    Software = 0,
    VulkanOptional = 1
};

enum class WindowState {
    Normal = 0,
    Minimized = 1,
    Maximized = 2,
    Closed = 3
};

struct VirtualWindow {
    int id = 0;
    std::string title;
    int x = 40;
    int y = 40;
    int width = 640;
    int height = 400;
    int zOrder = 0;
    WindowState state = WindowState::Normal;
    uint32_t bgColorArgb = 0xFF101828u;
    uint32_t accentColorArgb = 0xFF0A84FFu;
};

struct InputEvent {
    int type = 0; // 1=move, 2=down, 3=up, 4=keydown, 5=keyup
    int x = 0;
    int y = 0;
    int keyCode = 0;
};

class WindowManager {
public:
    VirtualWindow* createWindow(const std::string& title, int x, int y, int width, int height);
    bool closeWindow(int id);
    bool setWindowState(int id, WindowState state);
    bool moveWindow(int id, int x, int y);
    bool resizeWindow(int id, int width, int height);
    bool bringToFront(int id);
    int hitTestWindow(int x, int y) const;
    int hitTestTitleBar(int x, int y) const;
    VirtualWindow* findWindow(int id);
    const std::vector<VirtualWindow>& windows() const { return windows_; }
    void pushInput(const InputEvent& ev);
    bool popInput(InputEvent& out);
    size_t pendingInputCount() const { return inputQueue_.size(); }

private:
    void reindexZOrder();
    int nextId_ = 1;
    std::vector<VirtualWindow> windows_;
    std::vector<InputEvent> inputQueue_;
};

class SoftwareRenderer {
public:
    bool initialize(int width, int height, GraphicsBackend requestedBackend);
    void resize(int width, int height);
    void clear(uint32_t argb);
    void setPixel(int x, int y, uint32_t argb);
    uint32_t getPixel(int x, int y) const;
    void blendPixel(int x, int y, uint32_t argb);
    void fillRect(int x, int y, int w, int h, uint32_t argb);
    void fillRectAlpha(int x, int y, int w, int h, uint32_t argb);
    void drawRectBorder(int x, int y, int w, int h, uint32_t argb);
    int drawChar(int x, int y, char c, uint32_t argb, int scale = 1);
    int drawText(int x, int y, const std::string& text, uint32_t argb, int scale = 1);
    void drawCursor(int x, int y);
    void drawDesktopFrame(const WindowManager& wm, int pointerX, int pointerY);

    /* Pixel format conversions for Android ANativeWindow & Low Memory Mode */
    void convertToRGBA8888(std::vector<uint32_t>& out) const;
    void convertToRGB565(std::vector<uint16_t>& out) const;

    const uint32_t* pixels() const { return framebuffer_.data(); }
    int width() const { return width_; }
    int height() const { return height_; }
    GraphicsBackend activeBackend() const { return activeBackend_; }
    std::string backendStatus() const { return backendStatus_; }

private:
    int width_ = 0;
    int height_ = 0;
    GraphicsBackend activeBackend_ = GraphicsBackend::Software;
    std::string backendStatus_ = "Software Rasterizer (ARGB_8888)";
    std::vector<uint32_t> framebuffer_;
};

} // namespace mywinlator

#endif // MYWINLATOR_GRAPHICS_H
