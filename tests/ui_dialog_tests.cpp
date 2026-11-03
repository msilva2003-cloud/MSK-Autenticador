#include "ui_dialog.h"
#include <objidl.h>
#include <gdiplus.h>
#include <cstdio>
#include <cwchar>

namespace {
int mode = 0;
bool validation_kept_open = false;
bool timed_out = false;
HWND active = nullptr;

void CALLBACK shown(HWINEVENTHOOK, DWORD, HWND window, LONG object, LONG child, DWORD, DWORD) {
    if (object != OBJID_WINDOW || child != CHILDID_SELF) return;
    wchar_t name[128]{};
    GetClassNameW(window, name, 128);
    if (std::wcscmp(name, L"MSKAuthenticatorUpdateConfirmation") != 0) return;
    active = window;
    if (mode == 2) PostMessageW(window, WM_CLOSE, 0, 0);
    else if (mode == 3) PostMessageW(window, WM_KEYDOWN, VK_RETURN, 0);
    else if (mode >= 4) {
        HWND edit = GetDlgItem(window, 101);
        SetWindowTextW(edit, mode == 6 ? L"   " : L"  Conta de teste  ");
        if (mode == 6) {
            SendMessageW(window, WM_COMMAND, IDOK, 0);
            validation_kept_open = IsWindow(window) != FALSE;
            SetWindowTextW(edit, L"  Conta de teste  ");
        }
        PostMessageW(window, WM_COMMAND, mode == 5 ? IDCANCEL : IDOK, 0);
    } else PostMessageW(window, WM_COMMAND, mode == 1 ? IDOK : IDCANCEL, 0);
}

void CALLBACK timeout(HWND, UINT, UINT_PTR, DWORD) {
    timed_out = true;
    if (active && IsWindow(active)) PostMessageW(active, WM_CLOSE, 0, 0);
}
}

int wmain(int argc, wchar_t**) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok) return 1;
    if (argc > 1) {
        std::wstring name = L"Conta de exemplo";
        ui::prompt_account_name(nullptr, name);
        Gdiplus::GdiplusShutdown(token);
        CoUninitialize();
        return 0;
    }
    HWND owner = CreateWindowW(L"STATIC", L"Test owner", WS_OVERLAPPED,
        100, 100, 800, 600, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    HWINEVENTHOOK hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, nullptr,
        shown, GetCurrentProcessId(), 0, WINEVENT_OUTOFCONTEXT);
    if (!hook) return 1;
    bool passed = true;
    for (mode = 0; mode < 7; ++mode) {
        active = nullptr;
        timed_out = false;
        UINT_PTR timer = SetTimer(nullptr, 0, 5000, timeout);
        std::wstring name = L"Nome original";
        bool accepted = mode < 4 ? ui::confirm_update(owner, L"0.1.11") : ui::prompt_account_name(owner, name);
        KillTimer(nullptr, timer);
        bool okay = !timed_out && IsWindowEnabled(owner) &&
            accepted == (mode == 1 || mode == 4 || mode == 6);
        if (mode >= 4) okay = okay && name == (mode == 5 ? L"Nome original" : L"Conta de teste");
        if (mode == 6) okay = okay && validation_kept_open;
        std::printf("dialog_case=%d passed=%d\n", mode, okay);
        passed = passed && okay;
    }
    UnhookWinEvent(hook);
    DestroyWindow(owner);
    Gdiplus::GdiplusShutdown(token);
    CoUninitialize();
    return passed ? 0 : 1;
}
