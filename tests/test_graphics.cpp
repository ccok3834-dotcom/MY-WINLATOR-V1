#include <cstdio>
#include <cstdint>
#include <vector>
#include <string>
#include "graphics.h"

using namespace mywinlator;

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_passed++; } \
    else { g_failed++; std::fprintf(stderr, "[FAIL] Line %d: %s\n", __LINE__, msg); } \
} while (0)

int main() {
    std::printf("=== MY Winlator V1 Phase 5 Graphics Engine Test Suite ===\n");

    // 1. Framebuffer & Vulkan fallback
    SoftwareRenderer r;
    CHECK(r.initialize(320, 200, GraphicsBackend::VulkanOptional), "Init with optional Vulkan request");
    CHECK(r.activeBackend() == GraphicsBackend::Software, "Fallback to Software backend");
    CHECK(r.width() == 320 && r.height() == 200, "Framebuffer dimensions");

    // 2. Alpha blending exact check
    r.clear(0xFF000000u);
    r.blendPixel(10, 10, 0x80FFFFFFu); // ~50% white over black
    uint32_t blended = r.getPixel(10, 10);
    uint32_t br = (blended >> 16) & 0xFFu;
    CHECK(br >= 126 && br <= 130, "Alpha blend 0x80 white over black ~= 128");

    // 3. Pixel format conversion (ARGB -> RGBA & RGB565)
    r.setPixel(0, 0, 0xFFFF0000u); // pure red in ARGB
    std::vector<uint32_t> rgba;
    r.convertToRGBA8888(rgba);
    CHECK(rgba[0] == 0xFF0000FFu, "ARGB red converts to RGBA_8888 (0xFF0000FF)");

    std::vector<uint16_t> rgb565;
    r.convertToRGB565(rgb565);
    CHECK(rgb565[0] == 0xF800u, "ARGB red converts to RGB565 (0xF800)");

    // 4. Window Manager Create / Move / Resize / Z-Order / HitTest / Close
    WindowManager wm;
    auto* w1 = wm.createWindow("WIN1", 20, 20, 180, 120);
    CHECK(w1 != nullptr, "Created WIN1");
    int id1 = w1->id;
    auto* w2 = wm.createWindow("WIN2", 60, 40, 180, 120);
    CHECK(w2 != nullptr && wm.windows().size() == 2, "Created WIN2 (total 2)");
    int id2 = w2->id;
    CHECK(wm.hitTestWindow(80, 60) == id2, "WIN2 initially on top");
    CHECK(wm.bringToFront(id1), "Bring WIN1 to front");
    CHECK(wm.hitTestWindow(80, 60) == id1, "WIN1 now on top after bringToFront");
    CHECK(wm.hitTestTitleBar(30, 30) == id1, "Hit-test titlebar of WIN1");
    CHECK(wm.moveWindow(id1, 30, 30), "Move WIN1");
    CHECK(wm.resizeWindow(id1, 200, 130), "Resize WIN1");
    CHECK(wm.findWindow(id1)->width == 200 && wm.findWindow(id1)->height == 130, "WIN1 resized dims");

    // 5. Input queue (Mouse + Keyboard)
    wm.pushInput({1, 100, 80, 0});
    wm.pushInput({4, 0, 0, 65});
    InputEvent ev;
    CHECK(wm.popInput(ev) && ev.type == 1 && ev.x == 100 && ev.y == 80, "Pop mouse move event");
    CHECK(wm.popInput(ev) && ev.type == 4 && ev.keyCode == 65, "Pop keydown event");
    CHECK(wm.pendingInputCount() == 0, "Input queue drained");

    // 6. Full desktop frame + text + cursor rendering
    r.drawDesktopFrame(wm, 150, 100);
    // Titlebar of WIN1 starts at (30,30); white text drawn near (40,40)
    bool foundTextWhite = false;
    for (int y = 40; y < 48; ++y) {
        for (int x = 40; x < 65; ++x) {
            if (r.getPixel(x, y) == 0xFFFFFFFFu) foundTextWhite = true;
        }
    }
    CHECK(foundTextWhite, "Bitmap text rendered white pixels in window titlebar");
    // Cursor drawn at (150, 100) with black outline at (150, 100)
    CHECK(r.getPixel(150, 100) == 0xFF000000u, "Mouse cursor rendered at pointer position");

    CHECK(wm.closeWindow(id2), "Close WIN2");
    CHECK(wm.windows().size() == 1, "1 window remains after close");

    std::printf("Graphics Test Result: %d passed, %d failed\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
