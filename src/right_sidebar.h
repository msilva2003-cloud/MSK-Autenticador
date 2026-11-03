#pragma once

#include <windows.h>

namespace sidebar {

inline constexpr UINT callback_message = WM_APP + 41;
inline constexpr int width_dip = 240;

bool preferred();
void save_preference(bool enabled);

class RightSidebar {
public:
    RightSidebar() = default;
    RightSidebar(const RightSidebar&) = delete;
    RightSidebar& operator=(const RightSidebar&) = delete;
    ~RightSidebar();
    bool enable(HWND window);
    void disable(bool restore_window = true);
    void reposition(UINT dpi = 0);
    void notify(UINT event, LPARAM detail);
    void activate(bool active);
    void window_position_changed();
    void shell_restarted();
    bool enabled() const { return registered_; }
    RECT bounds() const { return bounds_; }

private:
    HWND window_ = nullptr;
    HMONITOR monitor_ = nullptr;
    RECT restore_{};
    RECT bounds_{};
    LONG_PTR style_ = 0;
    bool registered_ = false;
    bool positioning_ = false;
    bool fullscreen_ = false;
};

} // namespace sidebar
