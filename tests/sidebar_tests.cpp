#include "right_sidebar.h"
#include <shellapi.h>
#include <cstdio>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }

LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* bar = reinterpret_cast<sidebar::RightSidebar*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        auto* create = reinterpret_cast<CREATESTRUCTW*>(lparam);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    if (bar) {
        if (message == sidebar::callback_message) { bar->notify(static_cast<UINT>(wparam), lparam); return 0; }
        if (message == WM_ACTIVATE) bar->activate(LOWORD(wparam) != WA_INACTIVE);
        if (message == WM_WINDOWPOSCHANGED) bar->window_position_changed();
        if (message == WM_DESTROY) bar->disable(false);
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

RECT work_area(HMONITOR monitor) {
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    require(GetMonitorInfoW(monitor, &info) != FALSE, "monitor unavailable");
    return info.rcWork;
}

template<typename Predicate> bool until(Predicate predicate) {
    const auto deadline = GetTickCount64() + 3000;
    do {
        if (predicate()) return true;
        MSG message{};
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 20, QS_ALLINPUT);
    } while (GetTickCount64() < deadline);
    return predicate();
}
}

int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (!GetShellWindow()) { std::puts("SKIP: Windows shell unavailable"); return 77; }
    WNDCLASSW klass{};
    klass.hInstance = GetModuleHandleW(nullptr);
    klass.lpfnWndProc = procedure;
    klass.lpszClassName = L"MSKSidebarIsolatedTest";
    RegisterClassW(&klass);
    sidebar::RightSidebar bar;
    HWND window = CreateWindowW(klass.lpszClassName, L"Sidebar test", WS_OVERLAPPEDWINDOW,
        100, 100, 500, 600, nullptr, nullptr, klass.hInstance, &bar);
    HWND probe = nullptr;
    const HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
    const RECT before = work_area(monitor);
    int result = 0;
    try {
        require(window != nullptr, "test window unavailable");
        const auto original_style = GetWindowLongPtrW(window, GWL_STYLE);
        require(bar.enable(window), "shell rejected sidebar registration");
        const RECT bounds = bar.bounds();
        const int expected_width = MulDiv(240, static_cast<int>(GetDpiForWindow(window)), 96);
        require(bounds.right - bounds.left == expected_width, "sidebar is not half the former width");
        require(until([&] { return work_area(monitor).right == bounds.left; }), "work area was not reserved");
        const RECT reserved = work_area(monitor);
        require(reserved.left == before.left && reserved.top == before.top && reserved.bottom == before.bottom,
                "sidebar changed another screen edge");
        probe = CreateWindowW(L"STATIC", L"Maximized window test", WS_OVERLAPPEDWINDOW,
            before.left + 40, before.top + 40, 500, 400, nullptr, nullptr, klass.hInstance, nullptr);
        ShowWindow(probe, SW_MAXIMIZE);
        require(until([&] {
            RECT client{};
            GetClientRect(probe, &client);
            POINT corner{client.right, client.bottom};
            ClientToScreen(probe, &corner);
            return IsZoomed(probe) && corner.x <= reserved.right && corner.y <= reserved.bottom;
        }), "maximized probe overlaps reserved sidebar");
        DestroyWindow(probe); probe = nullptr;
        bar.reposition();
        const RECT repositioned = bar.bounds();
        require(EqualRect(&bounds, &repositioned) != FALSE, "reposition changed sidebar size");
        bar.disable();
        require(until([&] { const RECT now = work_area(monitor); return EqualRect(&now, &before) != FALSE; }),
                "undocking did not restore the work area");
        require(GetWindowLongPtrW(window, GWL_STYLE) == original_style, "floating window style not restored");
        ShowWindow(window, SW_MAXIMIZE);
        require(bar.enable(window), "docking from maximized window failed");
        require(!IsZoomed(window), "sidebar remained maximized");
        DestroyWindow(window); window = nullptr;
        require(until([&] { const RECT now = work_area(monitor); return EqualRect(&now, &before) != FALSE; }),
                "closing sidebar did not release the work area");
        std::printf("PASS: reserved_width=%d, maximized probe respected sidebar, detach/close restored work area\n", expected_width);
    } catch (const std::exception& error) {
        std::printf("FAIL: %s\n", error.what());
        result = 1;
    }
    if (probe) DestroyWindow(probe);
    bar.disable(false);
    if (window) DestroyWindow(window);
    return result;
}
