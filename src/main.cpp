#include "authenticator.h"
#include "clipboard_import.h"
#include "access.h"
#include "ui_dialog.h"
#include "update.h"
#include "qr_export.h"
#include "camera.h"
#include "right_sidebar.h"

#include <windows.h>
#include <windowsx.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <objbase.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace Gdiplus;

constexpr wchar_t window_class[] = L"MSKAuthenticatorWindow";
constexpr UINT_PTR timer_refresh = 1;
constexpr int edit_account = 1001;
constexpr int delete_account = 1002;
constexpr int export_account = 1003;
const UINT taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");

std::wstring account_title(const auth::Account& account);

struct State {
    HWND window = nullptr;
    HICON icon = nullptr;
    std::vector<auth::Account> accounts;
    std::wstring notice = L"Os códigos estão ocultos.";
    bool revealed = false;
    int hovered = -1;
    int focused = 0;
    float scroll = 0;
    float dpi = 1;
    bool compact = true;
    sidebar::RightSidebar sidebar;
    std::wstring copied_code;
    std::chrono::steady_clock::time_point copied_at{};
    std::chrono::steady_clock::time_point copied_toast_until{};
    bool copied_toast_visible = false;
    int drag_candidate = -1;
    int drag_target = -1;
    POINT drag_start{};
    bool dragging = false;
    std::chrono::steady_clock::time_point last_action = std::chrono::steady_clock::now();
    std::shared_ptr<update::Result> update_result;
    bool update_handled = false;
    bool about_page = false;
    bool update_available = false;
    bool update_attention_white = false;
    bool manual_update_check = false;
    std::wstring about_status = L"Clique em Verificar atualizações para consultar o GitHub.";
};

Color rgb(BYTE r, BYTE g, BYTE b) { return Color(255, r, g, b); }
float scale(const State& state, float value) { return value * state.dpi; }

void rounded(Graphics& graphics, RectF bounds, float radius, const Color& fill,
             const Color* border = nullptr, float border_width = 1) {
    GraphicsPath path;
    const float diameter = std::min(radius * 2, std::min(bounds.Width, bounds.Height));
    path.AddArc(bounds.X, bounds.Y, diameter, diameter, 180, 90);
    path.AddArc(bounds.GetRight() - diameter, bounds.Y, diameter, diameter, 270, 90);
    path.AddArc(bounds.GetRight() - diameter, bounds.GetBottom() - diameter, diameter, diameter, 0, 90);
    path.AddArc(bounds.X, bounds.GetBottom() - diameter, diameter, diameter, 90, 90);
    path.CloseFigure();
    SolidBrush brush(fill);
    graphics.FillPath(&brush, &path);
    if (border) {
        Pen pen(*border, border_width);
        graphics.DrawPath(&pen, &path);
    }
}

void label(Graphics& graphics, const State& state, const std::wstring& value,
           RectF bounds, float font_size, Color color, bool bold = false,
           StringAlignment alignment = StringAlignmentNear) {
    FontFamily family(L"Segoe UI");
    Font font(&family, scale(state, std::max(12.0f, font_size)), bold ? FontStyleBold : FontStyleRegular, UnitPixel);
    SolidBrush brush(color);
    StringFormat format;
    format.SetAlignment(alignment);
    format.SetLineAlignment(StringAlignmentCenter);
    format.SetTrimming(StringTrimmingEllipsisCharacter);
    format.SetFormatFlags(StringFormatFlagsNoWrap);
    graphics.DrawString(value.c_str(), -1, &font, bounds, &format, &brush);
}

void line(Graphics& graphics, Color color, float x1, float y1, float x2, float y2, float width = 1) {
    Pen pen(color, width);
    graphics.DrawLine(&pen, x1, y1, x2, y2);
}

RectF button_rect(const State& state, int id) {
    if (state.compact) {
        RECT client{};
        GetClientRect(state.window, &client);
        return RectF(scale(state, 12), scale(state, (state.about_page ? 226.0f : 94.0f) + id * 42.0f),
                     static_cast<float>(client.right) - scale(state, 24), scale(state, 34));
    }
    const float x = scale(state, 28), y = scale(state, state.about_page ? 225.0f : 167.0f);
    if (id == 0) return RectF(x, y, scale(state, 145), scale(state, 35));
    return RectF(x + scale(state, 155), y, scale(state, 155), scale(state, 35));
}

bool inside(RectF area, float x, float y) {
    return x >= area.X && x <= area.GetRight() && y >= area.Y && y <= area.GetBottom();
}

RectF about_tab_bounds(const State& state, float width) {
    if (state.compact)
        return RectF(width - scale(state, 70), scale(state, 10), scale(state, 58), scale(state, 30));
    return RectF(width - scale(state, 96), scale(state, 13), scale(state, 68), scale(state, 32));
}

RectF dock_toggle_bounds(const State& state, float width) {
    if (state.compact) return RectF(scale(state, 12), scale(state, 50), width - scale(state, 24), scale(state, 30));
    if (state.about_page) return RectF(scale(state, 48), scale(state, 340), scale(state, 220), scale(state, 32));
    return RectF(width - scale(state, 176), scale(state, 207), scale(state, 148), scale(state, 26));
}

void draw_dock_toggle(Graphics& graphics, const State& state, float width) {
    const auto bounds = dock_toggle_bounds(state, width);
    const Color fill = state.hovered == 11 ? rgb(33, 65, 73) : rgb(24, 39, 56);
    const Color border = state.sidebar.enabled() ? rgb(98, 223, 178) : rgb(58, 79, 100);
    rounded(graphics, bounds, scale(state, 7), fill, &border, scale(state, 1));
    label(graphics, state, state.sidebar.enabled() ? L"Soltar da lateral" : L"Fixar à direita",
          bounds, 12, rgb(225, 238, 247), true, StringAlignmentCenter);
}

void draw_about_tab(Graphics& graphics, const State& state, float width) {
    const auto bounds = about_tab_bounds(state, width);
    const bool attention = state.update_available && !state.about_page;
    const Color fill = attention ? (state.update_attention_white ? rgb(255, 255, 255) : rgb(210, 48, 58))
                                : state.hovered == 10 ? rgb(33, 51, 70) : rgb(24, 39, 56);
    const Color border = attention ? rgb(210, 48, 58) : rgb(58, 79, 100);
    const Color text_color = attention ? (state.update_attention_white ? rgb(190, 30, 40) : rgb(255, 255, 255))
                                       : rgb(225, 238, 247);
    rounded(graphics, bounds, scale(state, 8), fill, &border, scale(state, 1));
    label(graphics, state, state.about_page ? L"Contas" : L"Sobre", bounds, 10,
          text_color, true, StringAlignmentCenter);
}

void begin_update_check(State& state) {
    if (state.manual_update_check) return;
    state.update_result = std::make_shared<update::Result>();
    state.update_handled = false;
    state.manual_update_check = true;
    state.update_available = false;
    state.update_attention_white = false;
    state.about_status = L"Buscando versão e conferindo o instalador...";
    update::check_in_background(state.update_result, update::installed_copy());
    InvalidateRect(state.window, nullptr, FALSE);
}

float content_top(const State& state) { return scale(state, state.compact ? 205.0f : 237.0f); }
float card_height(const State& state) { return scale(state, state.compact ? 164.0f : 100.0f); }
float card_step(const State& state) { return scale(state, state.compact ? 172.0f : 108.0f); }
float footer_gap(const State& state) { return scale(state, state.compact ? 72.0f : 48.0f); }
float card_margin(const State& state) { return scale(state, state.compact ? 12.0f : 28.0f); }

RectF card_bounds(const State& state, float width, int index) {
    const float margin = card_margin(state);
    return RectF(margin, content_top(state) + index * card_step(state) - state.scroll,
                 width - 2 * margin, card_height(state));
}

RectF code_bounds(const State& state, float width, int index) {
    auto card = card_bounds(state, width, index);
    if (state.compact) return RectF(card.X + scale(state, 10), card.Y + scale(state, 58),
                                   card.Width - scale(state, 20), scale(state, 38));
    return RectF(card.GetRight() - scale(state, 155), card.Y + scale(state, 9),
                 scale(state, 142), scale(state, 43));
}

RectF action_bounds(const State& state, float width, int index, int action) {
    auto card = card_bounds(state, width, index);
    if (state.compact) {
        const int column = action == edit_account ? 0 : action == delete_account ? 1 : 2;
        const float action_width = (card.Width - scale(state, 12)) / 3;
        return RectF(card.X + scale(state, 6) + column * action_width,
                     card.Y + scale(state, 132), action_width, scale(state, 24));
    }
    const float offset = action == edit_account ? 60.0f : action == delete_account ? 128.0f : 196.0f;
    return RectF(card.X + scale(state, offset),
                 card.Y + scale(state, 74), scale(state, 65), scale(state, 21));
}

int account_at(const State& state, float width, float height, float x, float y) {
    if (y < content_top(state) || y >= height - footer_gap(state)) return -1;
    for (int index = 0; index < static_cast<int>(state.accounts.size()); ++index) {
        if (inside(card_bounds(state, width, index), x, y)) return index;
    }
    return -1;
}

void wipe_accounts(State& state) {
    for (auto& account : state.accounts) auth::wipe(account.secret);
}

void hide(State& state) {
    if (!state.revealed) return;
    state.revealed = false;
    state.copied_toast_visible = false;
    wipe_accounts(state);
    state.notice = L"Os códigos estão ocultos.";
    InvalidateRect(state.window, nullptr, FALSE);
}

void show(State& state) {
    auto loaded = auth::load_vault();
    wipe_accounts(state);
    state.accounts = std::move(loaded);
    state.revealed = true;
    state.last_action = std::chrono::steady_clock::now();
    state.notice = L"Códigos visíveis. Dê dois cliques em um código para copiar.";
    InvalidateRect(state.window, nullptr, FALSE);
}

void add_imported(State& state, std::vector<auth::Account> imported) {
    auto full = auth::load_vault();
    int added = 0;
    for (auto& account : imported) {
        const bool duplicate = std::any_of(full.begin(), full.end(), [&](const auth::Account& saved) {
            return saved.name == account.name && saved.issuer == account.issuer &&
                   saved.secret == account.secret;
        });
        if (!duplicate) {
            full.push_back(std::move(account));
            ++added;
        }
    }
    if (added == 0) {
        state.notice = L"Esse QR não contém contas novas.";
        InvalidateRect(state.window, nullptr, FALSE);
        return;
    }
    auth::save_vault(full);
    if (state.revealed) {
        state.accounts = std::move(full);
    } else {
        for (auto& account : full) auth::wipe(account.secret);
        state.accounts = std::move(full);
    }
    state.notice = std::to_wstring(added) + L" conta(s) importada(s). Se houver vários QRs, importe cada imagem.";
    InvalidateRect(state.window, nullptr, FALSE);
}

void paste_qr(State& state) {
    std::vector<auth::Account> imported;
    try {
        imported = clipboard_import::read(state.window);
    } catch (const auth::QrError& error) {
        switch (error.kind) {
        case auth::QrErrorKind::Unreadable: state.notice = L"QR ilegível. Copie uma imagem maior, sem cortes."; break;
        case auth::QrErrorKind::NotTotp: state.notice = L"Esse QR não é de autenticação TOTP."; break;
        case auth::QrErrorKind::Multiple: state.notice = L"Há vários QRs. Copie apenas um de cada vez."; break;
        case auth::QrErrorKind::InvalidData: state.notice = L"O QR contém dados de autenticação inválidos."; break;
        }
        InvalidateRect(state.window, nullptr, FALSE);
        return;
    } catch (const clipboard_import::Error& error) {
        state.notice = error.kind == clipboard_import::ErrorKind::Busy
            ? L"Área de transferência ocupada. Tente novamente."
            : error.kind == clipboard_import::ErrorKind::NoImage
                ? L"Copie uma imagem de QR e pressione Ctrl+V."
                : L"Imagem copiada inválida. Use Escolher imagem.";
        InvalidateRect(state.window, nullptr, FALSE);
        return;
    } catch (...) {
        state.notice = L"Falha na leitura da imagem. Tente novamente.";
        InvalidateRect(state.window, nullptr, FALSE);
        return;
    }
    try { add_imported(state, std::move(imported)); }
    catch (...) {
        state.notice = L"Não foi possível salvar no cofre. Tente novamente.";
        InvalidateRect(state.window, nullptr, FALSE);
    }
}

void import_qr(State& state) {
    HMENU menu = CreatePopupMenu();
    if (!menu) throw std::runtime_error("Menu indisponivel");
    AppendMenuW(menu, MF_STRING, 1, L"Escolher imagem de QR...");
    AppendMenuW(menu, MF_STRING, 2, L"Ler QR pela câmera...");
    AppendMenuW(menu, MF_STRING, 3, L"Colar imagem do QR (Ctrl+V)");
    const auto button = button_rect(state, 0);
    POINT position{static_cast<LONG>(button.X), static_cast<LONG>(button.GetBottom())};
    ClientToScreen(state.window, &position);
    const auto choice = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN,
                                       position.x, position.y, 0, state.window, nullptr);
    DestroyMenu(menu);
    if (choice == 3) {
        paste_qr(state);
        return;
    }
    if (choice == 2) {
        try {
            auto imported = camera::scan(state.window);
            if (!imported.empty()) add_imported(state, std::move(imported));
        } catch (const std::exception&) {
            MessageBoxW(state.window,
                L"Não foi possível ler a câmera. Verifique a conexão e a permissão de câmera no Windows.",
                L"MSK Authenticator", MB_OK | MB_ICONERROR);
        }
        return;
    }
    if (choice != 1) return;
    wchar_t filename[MAX_PATH]{};
    OPENFILENAMEW options{};
    options.lStructSize = sizeof(options);
    options.hwndOwner = state.window;
    options.lpstrFilter = L"Imagens de QR\0*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff\0Todos os arquivos\0*.*\0";
    options.lpstrFile = filename;
    options.nMaxFile = MAX_PATH;
    options.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&options)) return;
    try {
        auto imported = auth::read_qr_image(filename);
        SecureZeroMemory(filename, sizeof(filename));
        add_imported(state, std::move(imported));
    } catch (...) {
        SecureZeroMemory(filename, sizeof(filename));
        throw;
    }
}

void act(State& state, int id) {
    state.last_action = std::chrono::steady_clock::now();
    if (id == 0) import_qr(state);
    if (id == 1) {
        if (state.revealed) hide(state);
        else show(state);
    }
}

void clear_copied_code(State& state) {
    if (state.copied_code.empty()) return;
    if (OpenClipboard(state.window)) {
        HANDLE data = GetClipboardData(CF_UNICODETEXT);
        if (data) {
            const auto* text = static_cast<const wchar_t*>(GlobalLock(data));
            if (text) {
                const bool same = state.copied_code == text;
                GlobalUnlock(data);
                if (same) EmptyClipboard();
            }
        }
        CloseClipboard();
    }
    SecureZeroMemory(state.copied_code.data(), state.copied_code.size() * sizeof(wchar_t));
    state.copied_code.clear();
}

void copy_account_code(State& state, int index) {
    if (!state.revealed || index < 0 || index >= static_cast<int>(state.accounts.size())) return;
    const auto now = std::chrono::system_clock::now();
    const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count();
    auto code = auth::totp(state.accounts[index], seconds);
    if (!OpenClipboard(state.window)) {
        SecureZeroMemory(code.data(), code.size() * sizeof(wchar_t));
        state.notice = L"A área de transferência está ocupada. Tente novamente.";
        InvalidateRect(state.window, nullptr, FALSE);
        return;
    }
    const auto bytes = (code.size() + 1) * sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    bool copied = false;
    if (memory) {
        void* buffer = GlobalLock(memory);
        if (buffer) {
            std::memcpy(buffer, code.c_str(), bytes);
            GlobalUnlock(memory);
            if (EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, memory)) {
                copied = true;
                memory = nullptr;
            }
        }
        if (memory) GlobalFree(memory);
    }
    CloseClipboard();
    if (copied) {
        SecureZeroMemory(state.copied_code.data(), state.copied_code.size() * sizeof(wchar_t));
        state.copied_code = code;
        state.copied_at = std::chrono::steady_clock::now();
        state.copied_toast_until = state.copied_at + std::chrono::seconds(2);
        state.copied_toast_visible = true;
        state.last_action = state.copied_at;
    } else {
        state.notice = L"Não foi possível copiar o código.";
    }
    SecureZeroMemory(code.data(), code.size() * sizeof(wchar_t));
    InvalidateRect(state.window, nullptr, FALSE);
}

void change_account(State& state, int index, int action) {
    if (index < 0 || index >= static_cast<int>(state.accounts.size())) return;
    std::wstring new_name = account_title(state.accounts[index]);
    if (action == edit_account && !ui::prompt_account_name(state.window, new_name)) return;
    if (action == delete_account) {
        auto question = L"Excluir a conta \"" + new_name + L"\" deste computador?\nEssa ação não pode ser desfeita pelo aplicativo.";
        if (MessageBoxW(state.window, question.c_str(), L"Confirmar exclusão",
                        MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) return;
    }
    auto full = auth::load_vault();
    if (index >= static_cast<int>(full.size()) ||
        full[index].name != state.accounts[index].name ||
        full[index].issuer != state.accounts[index].issuer) {
        throw std::runtime_error("A lista de contas mudou. Abra o aplicativo novamente.");
    }
    if (action == edit_account) full[index].issuer = new_name;
    else full.erase(full.begin() + index);
    auth::save_vault(full);
    state.accounts = std::move(full);
    if (!state.revealed) wipe_accounts(state);
    state.notice = action == edit_account ? L"Nome da conta atualizado." : L"Conta excluída deste computador.";
    InvalidateRect(state.window, nullptr, FALSE);
}

void reorder_accounts(State& state, int source, int target) {
    const int count = static_cast<int>(state.accounts.size());
    if (source < 0 || target < 0 || source >= count || target >= count || source == target) return;
    auto full = auth::load_vault();
    if (static_cast<int>(full.size()) != count) throw std::runtime_error("A lista de contas mudou.");
    for (int i = 0; i < count; ++i) {
        if (full[i].name != state.accounts[i].name || full[i].issuer != state.accounts[i].issuer)
            throw std::runtime_error("A lista de contas mudou.");
    }
    auto moved = std::move(full[source]);
    full.erase(full.begin() + source);
    full.insert(full.begin() + target, std::move(moved));
    auth::save_vault(full);
    state.accounts = std::move(full);
    if (!state.revealed) wipe_accounts(state);
    state.notice = L"Ordem das contas salva.";
    InvalidateRect(state.window, nullptr, FALSE);
}

void draw_button(Graphics& graphics, const State& state, int id, const std::wstring& text) {
    auto rect = button_rect(state, id);
    const bool active = state.hovered == id;
    const bool primary = id == 0;
    Color fill = primary ? (active ? rgb(122, 239, 200) : rgb(98, 223, 178))
                         : (active ? rgb(33, 51, 70) : rgb(24, 39, 56));
    Color border = primary ? rgb(98, 223, 178) : rgb(58, 79, 100);
    rounded(graphics, rect, scale(state, 9), fill, &border, scale(state, 1));
    if (state.focused == id) {
        RectF focus(rect.X - scale(state, 3), rect.Y - scale(state, 3),
                    rect.Width + scale(state, 6), rect.Height + scale(state, 6));
        Color focus_color = rgb(132, 227, 197);
        rounded(graphics, focus, scale(state, 11), Color(0, 0, 0, 0),
                &focus_color, scale(state, 1));
    }
    label(graphics, state, text, rect, 13, primary ? rgb(10, 39, 32) : rgb(225, 238, 247), true,
          StringAlignmentCenter);
}

std::wstring account_title(const auth::Account& account) {
    if (!account.issuer.empty()) return account.issuer;
    if (!account.name.empty()) return account.name;
    return L"Conta sem nome";
}

void draw_card(Graphics& graphics, const State& state, const auth::Account& account,
               float width, float y, int index, std::int64_t unix_seconds) {
    if (state.compact) {
        auto bounds = card_bounds(state, width, index);
        bounds.Y = y;
        const Color border = state.dragging && index == state.drag_target ? rgb(98, 223, 178) : rgb(43, 64, 83);
        rounded(graphics, bounds, scale(state, 9), rgb(20, 34, 49), &border, scale(state, 1));
        const float x = bounds.X + scale(state, 12);
        const float inner_width = bounds.Width - scale(state, 24);
        label(graphics, state, account_title(account), RectF(x, y + scale(state, 8), inner_width, scale(state, 25)),
              16, rgb(234, 244, 248), true);
        label(graphics, state, account.issuer.empty() ? L"Autenticação de dois fatores" : account.name,
              RectF(x, y + scale(state, 34), inner_width, scale(state, 20)), 12, rgb(151, 174, 191));
        std::wstring code = state.revealed ? auth::totp(account, unix_seconds)
            : account.digits == 8 ? L"••••  ••••" : L"•••  •••";
        if (state.revealed) code.insert(code.size() / 2, L" ");
        label(graphics, state, code, code_bounds(state, width, index), 24,
              state.revealed ? rgb(250, 253, 251) : rgb(104, 132, 149), true, StringAlignmentCenter);
        if (state.revealed) SecureZeroMemory(code.data(), code.size() * sizeof(wchar_t));
        const int remaining = account.period - static_cast<int>(unix_seconds % account.period);
        label(graphics, state, state.revealed ? L"Renova em " + std::to_wstring(remaining) + L" s" : L"Protegido",
              RectF(x, y + scale(state, 98), inner_width, scale(state, 22)),
              12, rgb(153, 175, 190), false, StringAlignmentCenter);
        if (state.revealed) {
            RectF track(x, y + scale(state, 124), inner_width, scale(state, 3));
            rounded(graphics, track, scale(state, 1), rgb(42, 62, 79));
            track.Width *= static_cast<float>(remaining) / account.period;
            rounded(graphics, track, scale(state, 1), rgb(99, 224, 179));
        }
        label(graphics, state, L"Renomear", action_bounds(state, width, index, edit_account),
              12, rgb(139, 204, 190), false, StringAlignmentCenter);
        label(graphics, state, L"Excluir", action_bounds(state, width, index, delete_account),
              12, rgb(214, 156, 157), false, StringAlignmentCenter);
        label(graphics, state, L"Exportar", action_bounds(state, width, index, export_account),
              12, rgb(139, 204, 190), false, StringAlignmentCenter);
        return;
    }
    const float x = scale(state, 28);
    RectF bounds(x, y, width - scale(state, 56), card_height(state));
    Color border = state.dragging && index == state.drag_target
                       ? rgb(98, 223, 178) : rgb(43, 64, 83);
    rounded(graphics, bounds, scale(state, 11), rgb(20, 34, 49), &border, scale(state, 1));

    RectF avatar(x + scale(state, 12), y + scale(state, 12), scale(state, 39), scale(state, 39));
    Color avatar_border = rgb(46, 120, 106);
    rounded(graphics, avatar, scale(state, 10), rgb(25, 83, 76), &avatar_border, scale(state, 1));
    const auto title = account_title(account);
    std::wstring initial = title.substr(0, 1);
    label(graphics, state, initial, avatar, 18, rgb(145, 242, 204), true, StringAlignmentCenter);

    const float text_x = x + scale(state, 63);
    const float right_panel = scale(state, 155);
    const float left_width = std::max(scale(state, 95), bounds.Width - right_panel - scale(state, 72));
    label(graphics, state, title, RectF(text_x, y + scale(state, 8), left_width, scale(state, 24)),
          16, rgb(234, 244, 248), true);
    const auto secondary = account.issuer.empty() ? L"Autenticação de dois fatores" : account.name;
    label(graphics, state, secondary, RectF(text_x, y + scale(state, 30), left_width, scale(state, 20)),
          10, rgb(151, 174, 191));
    label(graphics, state, L"TOTP   ·   " + std::to_wstring(account.digits) + L" dígitos",
          RectF(text_x, y + scale(state, 53), left_width, scale(state, 18)),
          9, rgb(111, 203, 176), true);

    const float code_x = bounds.GetRight() - right_panel;
    std::wstring code = state.revealed ? auth::totp(account, unix_seconds)
                                       : (account.digits == 8 ? L"••••  ••••" : L"•••  •••");
    if (state.revealed) code.insert(code.size() / 2, L" ");
    label(graphics, state, code,
          RectF(code_x, y + scale(state, 8), right_panel - scale(state, 13), scale(state, 41)),
          22, state.revealed ? rgb(250, 253, 251) : rgb(104, 132, 149), true,
          StringAlignmentFar);
    if (state.revealed) SecureZeroMemory(code.data(), code.size() * sizeof(wchar_t));

    if (state.revealed) {
        const int remaining = account.period - static_cast<int>(unix_seconds % account.period);
        label(graphics, state, L"Renova em " + std::to_wstring(remaining) + L" s",
              RectF(code_x, y + scale(state, 51), right_panel - scale(state, 13), scale(state, 17)),
              9, rgb(153, 175, 190), false, StringAlignmentFar);
        RectF track(code_x + scale(state, 18), y + scale(state, 88),
                    right_panel - scale(state, 31), scale(state, 3));
        rounded(graphics, track, scale(state, 2), rgb(42, 62, 79));
        track.Width *= static_cast<float>(remaining) / account.period;
        rounded(graphics, track, scale(state, 2), rgb(99, 224, 179));
    } else {
        label(graphics, state, L"Protegido",
              RectF(code_x, y + scale(state, 50), right_panel - scale(state, 13), scale(state, 18)),
              9, rgb(131, 158, 173), false, StringAlignmentFar);
    }
    label(graphics, state, L"Renomear",
          action_bounds(state, width, index, edit_account),
          9, rgb(139, 204, 190), false, StringAlignmentCenter);
    label(graphics, state, L"Excluir",
          action_bounds(state, width, index, delete_account),
          9, rgb(214, 156, 157), false, StringAlignmentCenter);
    label(graphics, state, L"Exportar",
          action_bounds(state, width, index, export_account),
          9, rgb(139, 204, 190), false, StringAlignmentCenter);
}

void draw_tip(Graphics& graphics, const State& state, float width, float y) {
    const float x = scale(state, 36);
    RectF bounds(x, y, width - scale(state, 72), scale(state, 102));
    Color border = rgb(40, 59, 76);
    rounded(graphics, bounds, scale(state, 13), rgb(17, 30, 44), &border, scale(state, 1));
    label(graphics, state, L"Privacidade primeiro",
          RectF(x + scale(state, 20), y + scale(state, 13), bounds.Width - scale(state, 40), scale(state, 27)),
          14, rgb(217, 235, 239), true);
    label(graphics, state, L"Chaves no cofre local do Windows.",
          RectF(x + scale(state, 20), y + scale(state, 48), bounds.Width - scale(state, 40), scale(state, 26)),
          12, rgb(137, 163, 179));
}

void paragraph(Graphics& graphics, const State& state, const std::wstring& value, RectF bounds, Color color) {
    FontFamily family(L"Segoe UI");
    Font font(&family, scale(state, 12), FontStyleRegular, UnitPixel);
    SolidBrush brush(color);
    StringFormat format;
    format.SetTrimming(StringTrimmingEllipsisWord);
    graphics.DrawString(value.c_str(), -1, &font, bounds, &format, &brush);
}

void paint_compact(Graphics& graphics, State& state, float width, float height) {
    const float margin = scale(state, 12);
    const float inner = width - margin * 2;
    if (state.icon) {
        Bitmap icon(state.icon);
        graphics.DrawImage(&icon, RectF(margin, scale(state, 12), scale(state, 24), scale(state, 24)));
    }
    label(graphics, state, L"MSK",
          RectF(scale(state, 44), scale(state, 8), width - scale(state, 120), scale(state, 16)),
          12, rgb(224, 239, 242), true);
    label(graphics, state, L"Authenticator",
          RectF(scale(state, 44), scale(state, 24), width - scale(state, 120), scale(state, 18)),
          12, rgb(224, 239, 242), true);
    draw_about_tab(graphics, state, width);
    draw_dock_toggle(graphics, state, width);
    if (state.about_page) {
        label(graphics, state, L"Sobre o módulo", RectF(margin, scale(state, 98), inner, scale(state, 28)),
              17, rgb(242, 250, 249), true);
        label(graphics, state, L"Versão " + std::wstring(update::current_version),
              RectF(margin, scale(state, 132), inner, scale(state, 22)), 13, rgb(137, 229, 189), true);
        paragraph(graphics, state, state.about_status, RectF(margin, scale(state, 162), inner, scale(state, 58)),
                  rgb(217, 235, 239));
        draw_button(graphics, state, 0, L"Verificar atualizações");
        if (state.update_available) draw_button(graphics, state, 1,
            update::installed_copy() ? L"Instalar atualização" : L"Baixar atualização");
        if (height > scale(state, 470))
            paragraph(graphics, state, L"A atualização preserva suas contas e chaves. O instalador é conferido por SHA-256.",
                      RectF(margin, scale(state, 320), inner, scale(state, 80)), rgb(159, 191, 199));
    } else {
        draw_button(graphics, state, 0, L"+ Adicionar QR");
        draw_button(graphics, state, 1, state.revealed ? L"Ocultar códigos" : L"Mostrar códigos");
        label(graphics, state, L"CONTAS  " + std::to_wstring(state.accounts.size()),
              RectF(margin, scale(state, 177), inner, scale(state, 22)), 12, rgb(136, 165, 183), true);
        const float top = content_top(state);
        const float bottom = height - footer_gap(state);
        graphics.SetClip(RectF(0, top, width, std::max(0.0f, bottom - top)));
        if (state.accounts.empty()) {
            paragraph(graphics, state, L"Nenhuma conta cadastrada. Use Adicionar QR ou cole uma imagem com Ctrl+V.",
                      RectF(margin, top + scale(state, 12), inner, scale(state, 100)), rgb(159, 191, 199));
        } else {
            const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::system_clock::now().time_since_epoch()).count();
            for (int index = 0; index < static_cast<int>(state.accounts.size()); ++index) {
                const float y = top + index * card_step(state) - state.scroll;
                if (y + card_height(state) < top || y > bottom) continue;
                draw_card(graphics, state, state.accounts[index], width, y, index, seconds);
            }
        }
        graphics.ResetClip();
    }
    line(graphics, rgb(37, 54, 71), margin, height - scale(state, 64), width - margin, height - scale(state, 64));
    paragraph(graphics, state, state.copied_toast_visible ? L"Código copiado." :
              state.dragging ? L"Solte o cartão na posição desejada." : state.notice,
              RectF(margin, height - scale(state, 54), inner, scale(state, 48)), rgb(143, 174, 188));
}

void paint(HWND window, State& state, HDC hdc) {
    RECT client{};
    GetClientRect(window, &client);
    const int width = std::max(1L, client.right), height = std::max(1L, client.bottom);
    Bitmap canvas(width, height, PixelFormat32bppPARGB);
    Graphics graphics(&canvas);
    graphics.SetSmoothingMode(SmoothingModeAntiAlias);
    graphics.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    graphics.Clear(rgb(11, 19, 32));

    if (state.compact) {
        paint_compact(graphics, state, static_cast<float>(width), static_cast<float>(height));
        Graphics screen(hdc);
        screen.DrawImage(&canvas, 0, 0, width, height);
        return;
    }

    const float w = static_cast<float>(width), h = static_cast<float>(height);
    const float margin = scale(state, 28);
    line(graphics, rgb(37, 54, 71), margin, scale(state, 56), w - margin, scale(state, 56));
    RectF brand(scale(state, 28), scale(state, 12), scale(state, 31), scale(state, 31));
    if (state.icon) {
        Bitmap icon_image(state.icon);
        graphics.DrawImage(&icon_image, brand);
    }
    label(graphics, state, L"MSK Authenticator",
          RectF(scale(state, 69), scale(state, 13), scale(state, 218), scale(state, 30)),
          13, rgb(224, 239, 242), true);
    draw_about_tab(graphics, state, w);
    if (!state.about_page) draw_dock_toggle(graphics, state, w);

    if (state.about_page) {
        RectF panel(margin, scale(state, 72), w - margin * 2, scale(state, 320));
        Color border = rgb(45, 83, 99);
        rounded(graphics, panel, scale(state, 13), rgb(20, 36, 52), &border, scale(state, 1));
        label(graphics, state, L"Sobre o módulo",
              RectF(panel.X + scale(state, 20), panel.Y + scale(state, 17),
                    panel.Width - scale(state, 40), scale(state, 30)),
              18, rgb(242, 250, 249), true);
        label(graphics, state, L"MSK Authenticator  ·  versão " + std::wstring(update::current_version),
              RectF(panel.X + scale(state, 20), panel.Y + scale(state, 55),
                    panel.Width - scale(state, 40), scale(state, 24)),
              11, rgb(159, 191, 199));
        label(graphics, state, state.about_status,
              RectF(panel.X + scale(state, 20), panel.Y + scale(state, 91),
                    panel.Width - scale(state, 40), scale(state, 48)),
              11, rgb(217, 235, 239));
        draw_button(graphics, state, 0, L"Verificar atualizações");
        if (state.update_available) draw_button(graphics, state, 1,
            update::installed_copy() ? L"Instalar atualização" : L"Baixar atualização");
        label(graphics, state, update::installed_copy()
                  ? L"O instalador é validado por SHA-256 antes da instalação."
                  : L"Baixar atualização abre a página da nova versão.",
              RectF(margin, scale(state, 278), w - margin * 2, scale(state, 34)),
              10, rgb(136, 165, 183));
        draw_dock_toggle(graphics, state, w);
        line(graphics, rgb(37, 54, 71), margin, h - scale(state, 42), w - margin, h - scale(state, 42));
        label(graphics, state, L"◈  Atualização e informações do módulo",
              RectF(margin, h - scale(state, 34), w - margin * 2, scale(state, 27)),
              10, rgb(143, 174, 188));
        Graphics screen(hdc);
        screen.DrawImage(&canvas, 0, 0, width, height);
        return;
    }

    RectF hero(margin, scale(state, 69), w - margin * 2, scale(state, 83));
    Color hero_border = rgb(45, 83, 99);
    rounded(graphics, hero, scale(state, 12), rgb(23, 50, 68), &hero_border, scale(state, 1));
    RectF strip(hero.X, hero.Y + scale(state, 13), scale(state, 3), hero.Height - scale(state, 26));
    rounded(graphics, strip, scale(state, 2), rgb(109, 226, 183));
    label(graphics, state, L"Seus códigos, sob seu controle",
          RectF(hero.X + scale(state, 20), hero.Y + scale(state, 10),
                hero.Width - scale(state, 40), scale(state, 33)),
          18, rgb(242, 250, 249), true);
    label(graphics, state, L"Códigos locais, protegidos pelo Windows.",
          RectF(hero.X + scale(state, 20), hero.Y + scale(state, 45),
                hero.Width - scale(state, 40), scale(state, 20)),
          10, rgb(159, 191, 199));

    draw_button(graphics, state, 0, L"+  Adicionar QR");
    draw_button(graphics, state, 1, state.revealed ? L"Ocultar códigos" : L"Mostrar códigos");
    if (state.copied_toast_visible) {
        RectF toast(w - margin - scale(state, 112), scale(state, 167),
                    scale(state, 112), scale(state, 35));
        rounded(graphics, toast, scale(state, 9), rgb(25, 83, 76));
        label(graphics, state, L"Copiado", toast, 11, rgb(145, 242, 204), true,
              StringAlignmentCenter);
    }
    label(graphics, state, L"CONTAS  " + std::to_wstring(state.accounts.size()),
          RectF(margin, scale(state, 211), scale(state, 250), scale(state, 20)),
          10, rgb(136, 165, 183), true);

    const float list_top = content_top(state);
    const float list_bottom = h - footer_gap(state);
    const float view_height = std::max(0.0f, list_bottom - list_top);
    graphics.SetClip(RectF(0, list_top, w, view_height));
    if (state.accounts.empty()) {
        RectF empty(margin, list_top, w - margin * 2, scale(state, 126));
        Color border = rgb(46, 68, 84);
        rounded(graphics, empty, scale(state, 14), rgb(19, 32, 47), &border, scale(state, 1));
        label(graphics, state, L"Nenhuma conta cadastrada",
              RectF(empty.X + scale(state, 20), empty.Y + scale(state, 24),
                    empty.Width - scale(state, 40), scale(state, 30)),
              16, rgb(226, 240, 242), true);
        label(graphics, state, L"Use Adicionar QR ou cole uma imagem com Ctrl+V.",
              RectF(empty.X + scale(state, 20), empty.Y + scale(state, 64),
                    empty.Width - scale(state, 40), scale(state, 25)),
              12, rgb(146, 172, 188));
    } else {
        const auto now = std::chrono::system_clock::now();
        const auto unix_seconds = std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count();
        for (int i = 0; i < static_cast<int>(state.accounts.size()); ++i) {
            float y = list_top + i * card_step(state) - state.scroll;
            if (y + card_height(state) < list_top || y > list_bottom) continue;
            draw_card(graphics, state, state.accounts[i], w, y, i, unix_seconds);
        }
        if (state.accounts.size() <= 2) {
            const float tip_y = list_top + state.accounts.size() * card_step(state) - state.scroll + scale(state, 2);
            if (tip_y + scale(state, 102) < list_bottom) draw_tip(graphics, state, w, tip_y);
        }
    }
    graphics.ResetClip();

    line(graphics, rgb(37, 54, 71), margin, h - scale(state, 42), w - margin, h - scale(state, 42));
    label(graphics, state, state.dragging ? L"◈  Solte o cartão na posição desejada."
                                          : L"◈  " + state.notice,
          RectF(margin, h - scale(state, 34), w - margin * 2, scale(state, 27)),
          10, rgb(143, 174, 188));
    Graphics screen(hdc);
    screen.DrawImage(&canvas, 0, 0, width, height);
}

void toggle_dock(State& state) {
    if (state.sidebar.enabled()) {
        state.sidebar.disable();
        sidebar::save_preference(false);
        state.notice = L"Janela solta. Use Fixar à direita para reservar a lateral.";
    } else if (state.sidebar.enable(state.window)) {
        sidebar::save_preference(true);
        state.notice = L"Lateral reservada. As outras janelas usam o espaço livre.";
    } else {
        state.notice = L"Não foi possível reservar a lateral do monitor.";
    }
    state.scroll = 0;
    state.last_action = std::chrono::steady_clock::now();
    InvalidateRect(state.window, nullptr, FALSE);
}

LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    auto* state = reinterpret_cast<State*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    try {
        if (taskbar_created && message == taskbar_created && state) {
            state->sidebar.shell_restarted();
            return 0;
        }
        switch (message) {
        case sidebar::callback_message:
            if (state) state->sidebar.notify(static_cast<UINT>(wparam), lparam);
            return 0;
        case WM_ACTIVATE:
            if (state) state->sidebar.activate(LOWORD(wparam) != WA_INACTIVE);
            break;
        case WM_WINDOWPOSCHANGED:
            if (state) state->sidebar.window_position_changed();
            break; // DefWindowProc must still generate WM_SIZE.
        case WM_DISPLAYCHANGE:
            if (state) state->sidebar.reposition();
            return 0;
        case WM_NCHITTEST:
            if (state && state->sidebar.enabled()) {
                const auto hit = DefWindowProcW(window, message, wparam, lparam);
                return hit == HTCAPTION ? HTCLIENT : hit;
            }
            break;
        case WM_SYSCOMMAND:
            if (state && state->sidebar.enabled()) {
                const auto command = wparam & 0xfff0;
                if (command == SC_MOVE || command == SC_SIZE || command == SC_MINIMIZE || command == SC_MAXIMIZE) return 0;
            }
            break;
        case WM_CLOSE:
            if (state) state->sidebar.disable(false);
            DestroyWindow(window);
            return 0;
        case WM_CREATE: {
            auto owned = std::make_unique<State>();
            owned->window = window;
            owned->dpi = static_cast<float>(GetDpiForWindow(window)) / 96.0f;
            owned->accounts = auth::load_vault();
            wipe_accounts(*owned);
            owned->icon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(101));
            SendMessageW(window, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(owned->icon));
            SendMessageW(window, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(owned->icon));
            BOOL dark = TRUE;
            DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(owned.release()));
            SetTimer(window, timer_refresh, 1000, nullptr);
            begin_update_check(*reinterpret_cast<State*>(GetWindowLongPtrW(window, GWLP_USERDATA)));
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT paint_info{};
            HDC hdc = BeginPaint(window, &paint_info);
            if (state) paint(window, *state, hdc);
            EndPaint(window, &paint_info);
            return 0;
        }
        case WM_SIZE:
            if (state) {
                RECT client{};
                GetClientRect(window, &client);
                const bool compact = client.right < scale(*state, 460);
                if (compact != state->compact) state->scroll = 0;
                state->compact = compact;
                const float available = std::max(0.0f,
                    static_cast<float>(client.bottom) - footer_gap(*state) - content_top(*state));
                state->scroll = std::clamp(state->scroll, 0.0f,
                    std::max(0.0f, state->accounts.size() * card_step(*state) - available));
                InvalidateRect(window, nullptr, FALSE);
            }
            return 0;
        case WM_DPICHANGED:
            if (state) {
                state->dpi = static_cast<float>(HIWORD(wparam)) / 96.0f;
                if (state->sidebar.enabled()) {
                    state->sidebar.reposition(HIWORD(wparam));
                    InvalidateRect(window, nullptr, FALSE);
                    return 0;
                }
                auto* suggested = reinterpret_cast<RECT*>(lparam);
                SetWindowPos(window, nullptr, suggested->left, suggested->top,
                             suggested->right - suggested->left, suggested->bottom - suggested->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
                InvalidateRect(window, nullptr, FALSE);
            }
            return 0;
        case WM_GETMINMAXINFO: {
            auto* info = reinterpret_cast<MINMAXINFO*>(lparam);
            const float dpi = state ? state->dpi : static_cast<float>(GetDpiForSystem()) / 96.0f;
            info->ptMinTrackSize = POINT{static_cast<LONG>(240 * dpi),
                static_cast<LONG>((state && state->sidebar.enabled() ? 100 : 480) * dpi)};
            return 0;
        }
        case WM_TIMER:
            if (state && wparam == timer_refresh) {
                if (state->update_available) {
                    state->update_attention_white = !state->update_attention_white;
                    if (!state->about_page) InvalidateRect(window, nullptr, FALSE);
                }
                if (state->copied_toast_visible &&
                    std::chrono::steady_clock::now() >= state->copied_toast_until) {
                    state->copied_toast_visible = false;
                    InvalidateRect(window, nullptr, FALSE);
                }
                if (!state->copied_code.empty() &&
                    std::chrono::steady_clock::now() - state->copied_at >= std::chrono::seconds(30)) {
                    clear_copied_code(*state);
                }
                if (state->revealed &&
                    std::chrono::steady_clock::now() - state->last_action > std::chrono::minutes(5)) hide(*state);
                else if (state->revealed) InvalidateRect(window, nullptr, FALSE);
                if (state->manual_update_check && state->update_result && !state->update_handled) {
                    bool finished = false, available = false, failed = false;
                    std::wstring version;
                    {
                        std::lock_guard lock(state->update_result->mutex);
                        finished = state->update_result->finished;
                        available = state->update_result->available;
                        failed = state->update_result->failed;
                        version = state->update_result->version;
                    }
                    if (finished) {
                        state->update_handled = true;
                        state->manual_update_check = false;
                        state->update_available = available;
                        state->update_attention_white = false;
                        state->about_status = failed ? L"Não foi possível consultar ou validar a atualização."
                            : available ? L"A versão " + version + L" está disponível."
                                        : L"Você já está usando a versão mais recente.";
                        InvalidateRect(window, nullptr, FALSE);
                    }
                }
            }
            return 0;
        case WM_MOUSEMOVE:
            if (state) {
                const float x = static_cast<float>(GET_X_LPARAM(lparam));
                const float y = static_cast<float>(GET_Y_LPARAM(lparam));
                if (state->drag_candidate >= 0 && (wparam & MK_LBUTTON)) {
                    const float distance = static_cast<float>(std::abs(GET_X_LPARAM(lparam) - state->drag_start.x) +
                                                               std::abs(GET_Y_LPARAM(lparam) - state->drag_start.y));
                    if (distance >= scale(*state, 7)) state->dragging = true;
                    if (state->dragging) {
                        RECT area{};
                        GetClientRect(window, &area);
                        const float bottom = static_cast<float>(area.bottom) - footer_gap(*state);
                        const float available = std::max(0.0f, bottom - content_top(*state));
                        const float maximum = std::max(0.0f,
                            state->accounts.size() * card_step(*state) - available);
                        if (y < content_top(*state) + scale(*state, 20))
                            state->scroll = std::max(0.0f, state->scroll - scale(*state, 12));
                        else if (y > bottom - scale(*state, 20))
                            state->scroll = std::min(maximum, state->scroll + scale(*state, 12));
                        const float position = y - content_top(*state) + state->scroll;
                        state->drag_target = std::clamp(static_cast<int>(position / card_step(*state)),
                                                         0, static_cast<int>(state->accounts.size()) - 1);
                        state->last_action = std::chrono::steady_clock::now();
                        SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
                        InvalidateRect(window, nullptr, FALSE);
                        return 0;
                    }
                }
                RECT area{};
                GetClientRect(window, &area);
                int hovered = inside(dock_toggle_bounds(*state, static_cast<float>(area.right)), x, y) ? 11 :
                              inside(about_tab_bounds(*state, static_cast<float>(area.right)), x, y) ? 10 :
                              inside(button_rect(*state, 0), x, y) ? 0 :
                              ((!state->about_page || state->update_available) && inside(button_rect(*state, 1), x, y)) ? 1 : -1;
                if (hovered < 0 && !state->about_page) {
                    const float bottom = static_cast<float>(area.bottom) - footer_gap(*state);
                    if (y >= content_top(*state) && y < bottom) {
                        for (int i = 0; i < static_cast<int>(state->accounts.size()); ++i) {
                            if (inside(action_bounds(*state, static_cast<float>(area.right), i, edit_account), x, y) ||
                                inside(action_bounds(*state, static_cast<float>(area.right), i, delete_account), x, y) ||
                                inside(action_bounds(*state, static_cast<float>(area.right), i, export_account), x, y) ||
                                (state->revealed && inside(code_bounds(*state, static_cast<float>(area.right), i), x, y))) {
                                hovered = 2;
                                break;
                            }
                        }
                    }
                }
                if (hovered != state->hovered) {
                    state->hovered = hovered;
                    InvalidateRect(window, nullptr, FALSE);
                }
            }
            return 0;
        case WM_SETCURSOR:
            if (state && state->dragging && LOWORD(lparam) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, IDC_SIZEALL));
                return TRUE;
            }
            if (state && LOWORD(lparam) == HTCLIENT && state->hovered >= 0) {
                SetCursor(LoadCursorW(nullptr, IDC_HAND));
                return TRUE;
            }
            break;
        case WM_LBUTTONDOWN:
            if (state) {
                SetFocus(window);
                const float x = static_cast<float>(GET_X_LPARAM(lparam));
                const float y = static_cast<float>(GET_Y_LPARAM(lparam));
                RECT client{};
                GetClientRect(window, &client);
                if (inside(dock_toggle_bounds(*state, static_cast<float>(client.right)), x, y)) {
                    toggle_dock(*state);
                    return 0;
                }
                if (inside(about_tab_bounds(*state, static_cast<float>(client.right)), x, y)) {
                    state->about_page = !state->about_page;
                    state->hovered = -1;
                    state->last_action = std::chrono::steady_clock::now();
                    InvalidateRect(window, nullptr, FALSE);
                    return 0;
                }
                if (state->about_page) {
                    if (inside(button_rect(*state, 0), x, y)) {
                        begin_update_check(*state);
                        return 0;
                    }
                    if (state->update_available && inside(button_rect(*state, 1), x, y) && state->update_result) {
                        if (!update::installed_copy()) {
                            const auto url = L"https://github.com/msilva2003-cloud/MSK-Autenticador/releases/tag/v" +
                                             state->update_result->version;
                            ShellExecuteW(window, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                            return 0;
                        }
                        if (ui::confirm_update(window, state->update_result->version)) {
                            if (update::launch_verified(*state->update_result)) {
                                state->sidebar.disable(false);
                                DestroyWindow(window);
                                return 0;
                            }
                            state->about_status = L"Não foi possível iniciar o instalador. Tente verificar novamente.";
                            state->update_available = false;
                            InvalidateRect(window, nullptr, FALSE);
                        }
                        return 0;
                    }
                    return 0;
                }
                for (int id = 0; id < 2; ++id) {
                    if (inside(button_rect(*state, id), x, y)) {
                        state->focused = id;
                        act(*state, id);
                        InvalidateRect(window, nullptr, FALSE);
                        return 0;
                    }
                }
                RECT area{};
                GetClientRect(window, &area);
                const float bottom = static_cast<float>(area.bottom) - footer_gap(*state);
                if (y >= content_top(*state) && y < bottom) {
                    for (int i = 0; i < static_cast<int>(state->accounts.size()); ++i) {
                        if (inside(action_bounds(*state, static_cast<float>(area.right), i, edit_account), x, y)) {
                            change_account(*state, i, edit_account);
                            return 0;
                        }
                        if (inside(action_bounds(*state, static_cast<float>(area.right), i, delete_account), x, y)) {
                            change_account(*state, i, delete_account);
                            return 0;
                        }
                        if (inside(action_bounds(*state, static_cast<float>(area.right), i, export_account), x, y)) {
                            hide(*state);
                            auto full = auth::load_vault();
                            if (i >= static_cast<int>(full.size()) ||
                                full[i].name != state->accounts[i].name ||
                                full[i].issuer != state->accounts[i].issuer)
                                throw std::runtime_error("A lista de contas mudou");
                            if (full[i].period != 30) {
                                MessageBoxW(window,
                                    L"O Google Authenticator não aceita a exportação desta conta com período diferente de 30 segundos.",
                                    L"Exportar QR", MB_OK | MB_ICONINFORMATION);
                                return 0;
                            }
                            qr_export::show(window, full[i]);
                            state->last_action = std::chrono::steady_clock::now();
                            return 0;
                        }
                    }
                    const int index = account_at(*state, static_cast<float>(area.right),
                                                 static_cast<float>(area.bottom), x, y);
                    if (index >= 0 && !(state->revealed &&
                        inside(code_bounds(*state, static_cast<float>(area.right), index), x, y))) {
                        state->drag_candidate = index;
                        state->drag_target = index;
                        state->drag_start = POINT{static_cast<LONG>(x), static_cast<LONG>(y)};
                        state->dragging = false;
                        SetCapture(window);
                        return 0;
                    }
                }
            }
            return 0;
        case WM_LBUTTONUP:
            if (state && state->drag_candidate >= 0) {
                const int source = state->drag_candidate;
                const int target = state->drag_target;
                const bool was_dragging = state->dragging;
                RECT area{};
                GetClientRect(window, &area);
                const float x = static_cast<float>(GET_X_LPARAM(lparam));
                const float y = static_cast<float>(GET_Y_LPARAM(lparam));
                const bool valid_drop = y >= content_top(*state) &&
                    y < static_cast<float>(area.bottom) - footer_gap(*state) &&
                    x >= card_margin(*state) && x <= static_cast<float>(area.right) - card_margin(*state);
                state->drag_candidate = -1;
                state->drag_target = -1;
                state->dragging = false;
                if (GetCapture() == window) ReleaseCapture();
                if (was_dragging && valid_drop) reorder_accounts(*state, source, target);
                InvalidateRect(window, nullptr, FALSE);
            }
            return 0;
        case WM_CAPTURECHANGED:
            if (state && state->drag_candidate >= 0) {
                state->drag_candidate = -1;
                state->drag_target = -1;
                state->dragging = false;
                InvalidateRect(window, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONDBLCLK:
            if (state && state->revealed) {
                const float x = static_cast<float>(GET_X_LPARAM(lparam));
                const float y = static_cast<float>(GET_Y_LPARAM(lparam));
                RECT area{};
                GetClientRect(window, &area);
                const float bottom = static_cast<float>(area.bottom) - footer_gap(*state);
                if (y >= content_top(*state) && y < bottom) {
                    for (int i = 0; i < static_cast<int>(state->accounts.size()); ++i) {
                        if (inside(code_bounds(*state, static_cast<float>(area.right), i), x, y)) {
                            copy_account_code(*state, i);
                            return 0;
                        }
                    }
                }
            }
            return 0;
        case WM_KEYDOWN:
            if (state) {
                if (wparam == VK_F9) { toggle_dock(*state); return 0; }
                if (!state->about_page && (wparam == L'V' || wparam == L'v') &&
                    (GetKeyState(VK_CONTROL) & 0x8000)) {
                    state->last_action = std::chrono::steady_clock::now();
                    paste_qr(*state);
                    return 0;
                }
                if (wparam == VK_TAB) {
                    state->focused = 1 - state->focused;
                    InvalidateRect(window, nullptr, FALSE);
                    return 0;
                }
                if (wparam == VK_RETURN || wparam == VK_SPACE) {
                    if (state->about_page) begin_update_check(*state);
                    else act(*state, state->focused);
                    return 0;
                }
                if (wparam == VK_ESCAPE) {
                    hide(*state);
                    return 0;
                }
            }
            break;
        case WM_MOUSEWHEEL:
            if (state && !state->about_page) {
                RECT area{};
                GetClientRect(window, &area);
                const float available = std::max(0.0f, static_cast<float>(area.bottom) -
                                                    footer_gap(*state) - content_top(*state));
                const float total = state->accounts.size() * card_step(*state);
                const float maximum = std::max(0.0f, total - available);
                state->scroll = std::clamp(state->scroll -
                    static_cast<float>(GET_WHEEL_DELTA_WPARAM(wparam)) / WHEEL_DELTA * scale(*state, 72),
                    0.0f, maximum);
                state->last_action = std::chrono::steady_clock::now();
                InvalidateRect(window, nullptr, FALSE);
            }
            return 0;
        case WM_DESTROY:
            KillTimer(window, timer_refresh);
            if (state) {
                state->sidebar.disable(false);
                clear_copied_code(*state);
                delete state;
                SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            }
            PostQuitMessage(0);
            return 0;
        default:
            break;
        }
    } catch (const std::exception&) {
        MessageBoxW(window, L"Não foi possível concluir a operação. Verifique o QR ou o cofre protegido.",
                    L"MSK Authenticator", MB_OK | MB_ICONERROR);
        return message == WM_CREATE ? -1 : 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    GdiplusStartupInput startup{};
    ULONG_PTR gdiplus_token = 0;
    if (GdiplusStartup(&gdiplus_token, &startup, nullptr) != Ok) {
        CoUninitialize();
        return 1;
    }
    try {
        if (!access::authenticate()) {
            GdiplusShutdown(gdiplus_token);
            CoUninitialize();
            return 0;
        }
    } catch (...) {
        MessageBoxW(nullptr, L"Não foi possível abrir a tela de senha.", L"MSK Authenticator",
                    MB_OK | MB_ICONERROR);
        GdiplusShutdown(gdiplus_token);
        CoUninitialize();
        return 1;
    }
    WNDCLASSEXW klass{};
    klass.cbSize = sizeof(klass);
    klass.hInstance = instance;
    klass.lpfnWndProc = window_proc;
    klass.style = CS_DBLCLKS;
    klass.lpszClassName = window_class;
    klass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    klass.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(101));
    klass.hIconSm = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(101), IMAGE_ICON,
                                                  GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
                                                  LR_SHARED));
    RegisterClassExW(&klass);
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int work_width = work.right - work.left;
    const int work_height = work.bottom - work.top;
    HWND window = CreateWindowExW(0, window_class, L"MSK Authenticator",
                                  WS_OVERLAPPEDWINDOW,
                                  work.left + (work_width - 240) / 2,
                                  work.top + (work_height - 680) / 2,
                                  240, 680, nullptr, nullptr, instance, nullptr);
    if (!window) {
        GdiplusShutdown(gdiplus_token);
        CoUninitialize();
        return 1;
    }
    ShowWindow(window, show);
    const float dpi = static_cast<float>(GetDpiForWindow(window)) / 96.0f;
    if (auto* state = reinterpret_cast<State*>(GetWindowLongPtrW(window, GWLP_USERDATA)))
        state->dpi = dpi;
    const int width = std::min(static_cast<int>(240 * dpi), work_width - static_cast<int>(28 * dpi));
    const int height = std::min(static_cast<int>(680 * dpi), work_height - static_cast<int>(28 * dpi));
    const int x = work.left + (work_width - width) / 2;
    const int y = work.top + (work_height - height) / 2;
    SetWindowPos(window, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
    if (auto* state = reinterpret_cast<State*>(GetWindowLongPtrW(window, GWLP_USERDATA))) {
        if (sidebar::preferred() && !state->sidebar.enable(window))
            state->notice = L"Não foi possível reservar a lateral. Use Fixar à direita.";
    }
    UpdateWindow(window);
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    GdiplusShutdown(gdiplus_token);
    CoUninitialize();
    return static_cast<int>(message.wParam);
}
