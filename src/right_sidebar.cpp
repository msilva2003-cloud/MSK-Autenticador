#include "right_sidebar.h"

#include <shellapi.h>

namespace sidebar {
namespace {
constexpr wchar_t settings_key[] = L"Software\\MSK\\Authenticator";

APPBARDATA data(HWND window) {
    APPBARDATA value{};
    value.cbSize = sizeof(value);
    value.hWnd = window;
    return value;
}
}

bool preferred() {
    DWORD value = 0, size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, settings_key, L"DockRight", RRF_RT_REG_DWORD,
                     nullptr, &value, &size) != ERROR_SUCCESS) return false;
    return value != 0;
}

void save_preference(bool enabled) {
    const DWORD value = enabled ? 1 : 0;
    RegSetKeyValueW(HKEY_CURRENT_USER, settings_key, L"DockRight", REG_DWORD, &value, sizeof(value));
}

RightSidebar::~RightSidebar() { disable(false); }

bool RightSidebar::enable(HWND window) {
    if (registered_) return true;
    if (IsZoomed(window) || IsIconic(window)) ShowWindow(window, SW_RESTORE);
    window_ = window;
    monitor_ = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
    GetWindowRect(window, &restore_);
    style_ = GetWindowLongPtrW(window, GWL_STYLE);
    auto bar = data(window);
    bar.uCallbackMessage = callback_message;
    if (!SHAppBarMessage(ABM_NEW, &bar)) return false;
    registered_ = true;
    positioning_ = true;
    SetWindowLongPtrW(window, GWL_STYLE, style_ & ~(WS_THICKFRAME | WS_MAXIMIZEBOX | WS_MINIMIZEBOX));
    SetWindowPos(window, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    positioning_ = false;
    reposition();
    return true;
}

void RightSidebar::disable(bool restore_window) {
    if (!registered_) return;
    registered_ = false;
    auto bar = data(window_);
    SHAppBarMessage(ABM_REMOVE, &bar);
    if (restore_window && IsWindow(window_)) {
        SetWindowLongPtrW(window_, GWL_STYLE, style_);
        SetWindowPos(window_, HWND_NOTOPMOST, restore_.left, restore_.top,
                     restore_.right - restore_.left, restore_.bottom - restore_.top,
                     SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
}

void RightSidebar::reposition(UINT dpi) {
    if (!registered_ || positioning_) return;
    positioning_ = true;
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    if (!GetMonitorInfoW(monitor_, &monitor)) {
        monitor_ = MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST);
        if (!GetMonitorInfoW(monitor_, &monitor)) { positioning_ = false; return; }
    }
    if (!dpi) dpi = GetDpiForWindow(window_);
    if (!dpi) dpi = 96;
    const int width = MulDiv(width_dip, static_cast<int>(dpi), 96);
    auto bar = data(window_);
    bar.uEdge = ABE_RIGHT;
    bar.rc = monitor.rcMonitor;
    bar.rc.left = bar.rc.right - width;
    SHAppBarMessage(ABM_QUERYPOS, &bar);
    bar.rc.left = bar.rc.right - width;
    SHAppBarMessage(ABM_SETPOS, &bar);
    bounds_ = bar.rc;
    SetWindowPos(window_, fullscreen_ ? HWND_BOTTOM : HWND_TOPMOST, bounds_.left, bounds_.top,
                 bounds_.right - bounds_.left, bounds_.bottom - bounds_.top, SWP_NOACTIVATE);
    positioning_ = false;
}

void RightSidebar::notify(UINT event, LPARAM detail) {
    if (!registered_) return;
    if (event == ABN_POSCHANGED) reposition();
    if (event == ABN_FULLSCREENAPP) {
        fullscreen_ = detail != FALSE;
        SetWindowPos(window_, fullscreen_ ? HWND_BOTTOM : HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

void RightSidebar::activate(bool active) {
    if (!registered_) return;
    auto bar = data(window_);
    bar.lParam = active;
    SHAppBarMessage(ABM_ACTIVATE, &bar);
}

void RightSidebar::window_position_changed() {
    if (!registered_ || positioning_) return;
    auto bar = data(window_);
    SHAppBarMessage(ABM_WINDOWPOSCHANGED, &bar);
}

void RightSidebar::shell_restarted() {
    if (!registered_) return;
    auto bar = data(window_);
    bar.uCallbackMessage = callback_message;
    registered_ = SHAppBarMessage(ABM_NEW, &bar) != 0;
    if (registered_) reposition();
    else {
        SetWindowLongPtrW(window_, GWL_STYLE, style_);
        SetWindowPos(window_, HWND_NOTOPMOST, restore_.left, restore_.top,
                     restore_.right - restore_.left, restore_.bottom - restore_.top,
                     SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
}

} // namespace sidebar
