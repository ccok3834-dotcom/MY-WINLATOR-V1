#include "graphics.h"
#include <algorithm>

namespace mywinlator {

void WindowManager::reindexZOrder() {
    for (size_t i = 0; i < windows_.size(); ++i) {
        windows_[i].zOrder = static_cast<int>(i);
    }
}

VirtualWindow* WindowManager::createWindow(const std::string& title, int x, int y, int width, int height) {
    VirtualWindow win;
    win.id = nextId_++;
    win.title = title;
    win.x = x;
    win.y = y;
    win.width = std::max(120, width);
    win.height = std::max(80, height);
    win.state = WindowState::Normal;
    win.zOrder = static_cast<int>(windows_.size());
    windows_.push_back(win);
    return &windows_.back();
}

VirtualWindow* WindowManager::findWindow(int id) {
    for (auto& w : windows_) {
        if (w.id == id) return &w;
    }
    return nullptr;
}

bool WindowManager::closeWindow(int id) {
    auto it = std::remove_if(windows_.begin(), windows_.end(),
                             [id](const VirtualWindow& w) { return w.id == id; });
    if (it == windows_.end()) return false;
    windows_.erase(it, windows_.end());
    reindexZOrder();
    return true;
}

bool WindowManager::setWindowState(int id, WindowState state) {
    VirtualWindow* w = findWindow(id);
    if (!w) return false;
    w->state = state;
    return true;
}

bool WindowManager::moveWindow(int id, int x, int y) {
    VirtualWindow* w = findWindow(id);
    if (!w) return false;
    w->x = x;
    w->y = y;
    return true;
}

bool WindowManager::resizeWindow(int id, int width, int height) {
    VirtualWindow* w = findWindow(id);
    if (!w) return false;
    w->width = std::max(120, width);
    w->height = std::max(80, height);
    return true;
}

bool WindowManager::bringToFront(int id) {
    auto it = std::find_if(windows_.begin(), windows_.end(),
                           [id](const VirtualWindow& w) { return w.id == id; });
    if (it == windows_.end()) return false;
    VirtualWindow copy = *it;
    windows_.erase(it);
    windows_.push_back(copy);
    reindexZOrder();
    return true;
}

int WindowManager::hitTestWindow(int x, int y) const {
    for (auto it = windows_.rbegin(); it != windows_.rend(); ++it) {
        if (it->state == WindowState::Minimized || it->state == WindowState::Closed) continue;
        if (x >= it->x && x < it->x + it->width && y >= it->y && y < it->y + it->height) {
            return it->id;
        }
    }
    return -1;
}

int WindowManager::hitTestTitleBar(int x, int y) const {
    for (auto it = windows_.rbegin(); it != windows_.rend(); ++it) {
        if (it->state == WindowState::Minimized || it->state == WindowState::Closed) continue;
        if (x >= it->x && x < it->x + it->width && y >= it->y && y < it->y + 30) {
            return it->id;
        }
    }
    return -1;
}

void WindowManager::pushInput(const InputEvent& ev) {
    if (inputQueue_.size() >= 256) {
        inputQueue_.erase(inputQueue_.begin());
    }
    inputQueue_.push_back(ev);
}

bool WindowManager::popInput(InputEvent& out) {
    if (inputQueue_.empty()) return false;
    out = inputQueue_.front();
    inputQueue_.erase(inputQueue_.begin());
    return true;
}

} // namespace mywinlator
