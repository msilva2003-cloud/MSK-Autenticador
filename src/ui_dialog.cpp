#include "ui_dialog.h"

#include <dwmapi.h>
#include <objidl.h>
#include <gdiplus.h>

namespace ui {
namespace {

using namespace Gdiplus;
constexpr wchar_t dialog_class[] = L"MSKAuthenticatorUpdateConfirmation";
constexpr DWORD dialog_style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
constexpr DWORD dialog_ex_style = WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT;

struct Confirmation {
    HWND owner = nullptr;
    HICON icon = nullptr;
    std::wstring version;
    std::wstring value;
    std::wstring error;
    HWND edit = nullptr;
    HFONT font = nullptr;
    HBRUSH edit_brush = nullptr;
    bool rename = false;
    float dpi = 1;
    bool accepted = false;
    ~Confirmation() {
        if (font) DeleteObject(font);
        if (edit_brush) DeleteObject(edit_brush);
    }
};

Color rgb(BYTE r, BYTE g, BYTE b) { return Color(255, r, g, b); }

void text(Graphics& graphics, const std::wstring& value, RectF bounds, float size,
          Color color, bool bold = false, bool centered = false) {
    FontFamily family(L"Segoe UI");
    Font font(&family, size, bold ? FontStyleBold : FontStyleRegular, UnitPixel);
    SolidBrush brush(color);
    StringFormat format;
    format.SetLineAlignment(StringAlignmentCenter);
    format.SetAlignment(centered ? StringAlignmentCenter : StringAlignmentNear);
    format.SetFormatFlags(StringFormatFlagsNoWrap);
    graphics.DrawString(value.c_str(), -1, &font, bounds, &format, &brush);
}

void paint(HWND window, const Confirmation& state, HDC dc) {
    RECT client{};
    GetClientRect(window, &client);
    Bitmap canvas(client.right, client.bottom, PixelFormat32bppPARGB);
    Graphics graphics(&canvas);
    graphics.SetSmoothingMode(SmoothingModeAntiAlias);
    graphics.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    graphics.Clear(rgb(11, 19, 32));
    const float d = state.dpi;
    if (state.icon) {
        Bitmap icon(state.icon);
        graphics.DrawImage(&icon, RectF(28 * d, 15 * d, 28 * d, 28 * d));
    }
    text(graphics, L"MSK Authenticator", RectF(66 * d, 14 * d, 300 * d, 30 * d),
         13 * d, rgb(224, 239, 242), true);
    Pen rule(rgb(37, 54, 71));
    graphics.DrawLine(&rule, 28 * d, 56 * d, 452 * d, 56 * d);
    text(graphics, state.rename ? L"Renomear conta" : L"Atualização disponível", RectF(28 * d, 78 * d, 424 * d, 36 * d),
         20 * d, rgb(242, 250, 249), true);
    if (state.rename) {
        text(graphics, L"Escolha o nome que será exibido na lista.",
             RectF(28 * d, 120 * d, 424 * d, 24 * d), 13 * d, rgb(159, 191, 199));
        text(graphics, L"NOME EXIBIDO", RectF(28 * d, 157 * d, 424 * d, 22 * d),
             12 * d, rgb(137, 229, 189), true);
        text(graphics, state.error, RectF(28 * d, 225 * d, 424 * d, 24 * d),
             12 * d, rgb(245, 165, 168));
    } else {
    text(graphics, L"Versão " + state.version, RectF(28 * d, 120 * d, 424 * d, 24 * d),
         12 * d, rgb(137, 229, 189), true);
    text(graphics, L"O módulo será fechado durante a instalação.",
         RectF(28 * d, 162 * d, 424 * d, 24 * d), 11 * d, rgb(159, 191, 199));
    text(graphics, L"Suas contas e chaves serão preservadas.",
         RectF(28 * d, 189 * d, 424 * d, 24 * d), 11 * d, rgb(159, 191, 199));
    }
    Graphics screen(dc);
    screen.DrawImage(&canvas, 0, 0, client.right, client.bottom);
}

void paint_button(const DRAWITEMSTRUCT& item, const Confirmation& state) {
    const float dpi = state.dpi;
    Graphics graphics(item.hDC);
    graphics.SetSmoothingMode(SmoothingModeAntiAlias);
    graphics.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    graphics.Clear(rgb(11, 19, 32));
    const bool primary = item.CtlID == IDOK;
    const bool pressed = (item.itemState & ODS_SELECTED) != 0;
    const Color fill = primary ? (pressed ? rgb(76, 196, 153) : rgb(98, 223, 178))
                               : (pressed ? rgb(33, 51, 70) : rgb(24, 39, 56));
    const Color border = (item.itemState & ODS_FOCUS) ? rgb(145, 242, 204)
                         : primary ? rgb(98, 223, 178) : rgb(58, 79, 100);
    const float width = static_cast<float>(item.rcItem.right - item.rcItem.left);
    const float height = static_cast<float>(item.rcItem.bottom - item.rcItem.top);
    const float diameter = 18 * dpi;
    GraphicsPath path;
    path.AddArc(1.0f, 1.0f, diameter, diameter, 180, 90);
    path.AddArc(width - diameter - 1, 1.0f, diameter, diameter, 270, 90);
    path.AddArc(width - diameter - 1, height - diameter - 1, diameter, diameter, 0, 90);
    path.AddArc(1.0f, height - diameter - 1, diameter, diameter, 90, 90);
    path.CloseFigure();
    SolidBrush brush(fill);
    Pen pen(border, dpi);
    graphics.FillPath(&brush, &path);
    graphics.DrawPath(&pen, &path);
    text(graphics, primary ? (state.rename ? L"Salvar" : L"Atualizar agora")
                           : (state.rename ? L"Cancelar" : L"Agora não"), RectF(0, 0, width, height),
         13 * dpi, primary ? rgb(10, 39, 32) : rgb(225, 238, 247), true, true);
}

void layout(HWND window, Confirmation& state, UINT dpi) {
    state.dpi = static_cast<float>(dpi) / 96;
    const auto px = [dpi](int value) { return MulDiv(value, static_cast<int>(dpi), 96); };
    const int button_y = state.rename ? 260 : 238;
    SetWindowPos(GetDlgItem(window, IDOK), nullptr, px(28), px(button_y), px(165), px(42),
                 SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(GetDlgItem(window, IDCANCEL), nullptr, px(203), px(button_y), px(124), px(42),
                 SWP_NOZORDER | SWP_NOACTIVATE);
    if (state.edit) {
        SetWindowPos(state.edit, nullptr, px(28), px(185), px(424), px(36), SWP_NOZORDER | SWP_NOACTIVATE);
        SendMessageW(state.edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(px(10), px(10)));
        HFONT font = CreateFontW(-px(16), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
            DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        if (font) {
            SendMessageW(state.edit, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
            if (state.font) DeleteObject(state.font);
            state.font = font;
        }
    }
    RECT frame{0, 0, px(480), px(state.rename ? 332 : 310)};
    AdjustWindowRectExForDpi(&frame, dialog_style, FALSE, dialog_ex_style, dpi);
    RECT owner{};
    if (state.owner) GetWindowRect(state.owner, &owner);
    else {
        MONITORINFO monitor{sizeof(MONITORINFO)};
        GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor);
        owner = monitor.rcWork;
    }
    const int width = frame.right - frame.left;
    const int height = frame.bottom - frame.top;
    SetWindowPos(window, nullptr, owner.left + (owner.right - owner.left - width) / 2,
                 owner.top + (owner.bottom - owner.top - height) / 2, width, height,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    InvalidateRect(window, nullptr, FALSE);
}

LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* state = reinterpret_cast<Confirmation*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    switch (message) {
    case WM_CREATE: {
        auto* creation = reinterpret_cast<CREATESTRUCTW*>(lparam);
        state = static_cast<Confirmation*>(creation->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
        state->icon = LoadIconW(creation->hInstance, MAKEINTRESOURCEW(101));
        SendMessageW(window, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(state->icon));
        if (state->rename) {
            state->edit_brush = CreateSolidBrush(RGB(20, 34, 49));
            state->edit = CreateWindowExW(0, L"EDIT", state->value.c_str(),
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL,
                0, 0, 0, 0, window, reinterpret_cast<HMENU>(101), creation->hInstance, nullptr);
            SendMessageW(state->edit, EM_LIMITTEXT, 120, 0);
        }
        for (int id : {IDOK, IDCANCEL})
            CreateWindowExW(0, L"BUTTON", id == IDOK ? (state->rename ? L"Salvar" : L"Atualizar agora")
                                                   : (state->rename ? L"Cancelar" : L"Agora não"),
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, 0, 0, 0, 0, window,
                reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), creation->hInstance, nullptr);
        return 0;
    }
    case WM_COMMAND:
        if (state && (LOWORD(wparam) == IDOK || LOWORD(wparam) == IDCANCEL)) {
            if (state->rename && LOWORD(wparam) == IDOK) {
                wchar_t input[121]{};
                GetWindowTextW(state->edit, input, 121);
                std::wstring value(input);
                const auto first = value.find_first_not_of(L" \t\r\n");
                if (first == std::wstring::npos) {
                    state->error = L"Digite um nome para a conta.";
                    InvalidateRect(window, nullptr, FALSE);
                    SetFocus(state->edit);
                    return 0;
                }
                state->value = value.substr(first, value.find_last_not_of(L" \t\r\n") - first + 1);
            }
            state->accepted = LOWORD(wparam) == IDOK;
            DestroyWindow(window);
            return 0;
        }
        break;
    case WM_CLOSE:
        DestroyWindow(window);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT info{};
        HDC dc = BeginPaint(window, &info);
        if (state) paint(window, *state, dc);
        EndPaint(window, &info);
        return 0;
    }
    case WM_DRAWITEM:
        if (state) {
            paint_button(*reinterpret_cast<DRAWITEMSTRUCT*>(lparam), *state);
            return TRUE;
        }
        break;
    case WM_CTLCOLOREDIT:
        if (state) {
            HDC dc = reinterpret_cast<HDC>(wparam);
            SetTextColor(dc, RGB(234, 244, 248));
            SetBkColor(dc, RGB(20, 34, 49));
            return reinterpret_cast<LRESULT>(state->edit_brush);
        }
        break;
    case WM_DPICHANGED:
        if (state) layout(window, *state, HIWORD(wparam));
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

bool run_dialog(Confirmation& state, const wchar_t* title) {
    HWND owner = state.owner;
    WNDCLASSW klass{};
    klass.hInstance = GetModuleHandleW(nullptr);
    klass.lpfnWndProc = procedure;
    klass.lpszClassName = dialog_class;
    klass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    RegisterClassW(&klass);
    HWND window = CreateWindowExW(dialog_ex_style, dialog_class, title,
        dialog_style, CW_USEDEFAULT, CW_USEDEFAULT, 480, 310, owner, nullptr, klass.hInstance, &state);
    if (!window) return false;
    BOOL dark = TRUE;
    DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    const bool owner_enabled = owner && IsWindowEnabled(owner);
    if (owner_enabled) EnableWindow(owner, FALSE);
    ShowWindow(window, SW_SHOW);
    layout(window, state, GetDpiForWindow(owner ? owner : window));
    UpdateWindow(window);
    SetFocus(state.rename ? state.edit : GetDlgItem(window, IDCANCEL));
    if (state.rename) SendMessageW(state.edit, EM_SETSEL, 0, -1);
    MSG message{};
    bool quit = false;
    while (IsWindow(window)) {
        const BOOL result = GetMessageW(&message, nullptr, 0, 0);
        if (result <= 0) { quit = result == 0; break; }
        if (message.message == WM_KEYDOWN && message.wParam == VK_ESCAPE) {
            SendMessageW(window, WM_COMMAND, IDCANCEL, 0);
            continue;
        }
        if (message.message == WM_KEYDOWN && message.wParam == VK_RETURN) {
            SendMessageW(window, WM_COMMAND,
                GetFocus() == GetDlgItem(window, IDOK) || (state.rename && GetFocus() == state.edit)
                    ? IDOK : IDCANCEL, 0);
            continue;
        }
        if (!IsDialogMessageW(window, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    }
    if (IsWindow(window)) DestroyWindow(window);
    if (owner_enabled) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }
    if (quit) PostQuitMessage(static_cast<int>(message.wParam));
    return state.accepted;
}

} // namespace

bool confirm_update(HWND owner, const std::wstring& version) {
    Confirmation state;
    state.owner = owner;
    state.version = version;
    return run_dialog(state, L"Atualizar MSK Authenticator");
}

bool prompt_account_name(HWND owner, std::wstring& name) {
    Confirmation state;
    state.owner = owner;
    state.rename = true;
    state.value = name;
    if (!run_dialog(state, L"Renomear conta")) return false;
    name = std::move(state.value);
    return true;
}

} // namespace ui
