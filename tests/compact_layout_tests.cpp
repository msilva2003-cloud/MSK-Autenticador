// Render the production layout with fictitious accounts; never start the app,
// authenticate, read the user's vault, register a sidebar, or check the network.
#include "../src/main.cpp"
#include <cstdio>
#include <cwchar>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }

void fits(RectF bounds, float width, float height) {
    require(bounds.Width > 0 && bounds.Height > 0 && bounds.X >= 0 && bounds.Y >= 0 &&
            bounds.GetRight() <= width + 1 && bounds.GetBottom() <= height + 1, "control outside compact window");
}

void save_preview(HBITMAP bitmap, const wchar_t* path) {
    UINT count = 0, size = 0;
    GetImageEncodersSize(&count, &size);
    std::vector<std::uint8_t> storage(size);
    auto* encoders = reinterpret_cast<ImageCodecInfo*>(storage.data());
    GetImageEncoders(count, size, encoders);
    for (UINT index = 0; index < count; ++index)
        if (std::wcscmp(encoders[index].MimeType, L"image/png") == 0) {
            Bitmap image(bitmap, nullptr);
            require(image.Save(path, &encoders[index].Clsid, nullptr) == Ok, "preview save failed");
            return;
        }
    throw std::runtime_error("PNG encoder unavailable");
}

void render(UINT dpi, int logical_width, bool about, const wchar_t* preview = nullptr) {
    const float d = static_cast<float>(dpi) / 96;
    const int width = MulDiv(logical_width, static_cast<int>(dpi), 96);
    const int height = MulDiv(780, static_cast<int>(dpi), 96);
    HWND window = CreateWindowW(L"STATIC", L"Fictitious compact layout", WS_POPUP,
        0, 0, width, height, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    require(window != nullptr, "preview window unavailable");
    HDC dc = CreateCompatibleDC(nullptr);
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width; info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32;
    void* pixels = nullptr;
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    HGDIOBJ old = SelectObject(dc, bitmap);
    try {
        State state;
        state.window = window; state.dpi = d; state.compact = true;
        state.icon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(101));
        state.about_page = about;
        state.update_available = true;
        state.about_status = L"Há uma nova versão disponível. Use Instalar atualização para continuar.";
        state.notice = L"Códigos visíveis. Dê dois cliques no código para copiar.";
        state.revealed = true;
        for (int index = 0; index < 3; ++index) {
            auth::Account account;
            account.issuer = index == 0 ? L"Eproc/TJSP" : index == 1 ? L"Conta de exemplo" : L"Nome longo de conta de exemplo";
            account.name = L"Usuário de exemplo";
            account.digits = index == 1 ? 8 : 6;
            account.secret.assign(20, 1); // Fictitious key, never stored.
            state.accounts.push_back(std::move(account));
        }
        fits(about_tab_bounds(state, static_cast<float>(width)), static_cast<float>(width), static_cast<float>(height));
        fits(dock_toggle_bounds(state, static_cast<float>(width)), static_cast<float>(width), static_cast<float>(height));
        for (int id = 0; id < 2; ++id) fits(button_rect(state, id), static_cast<float>(width), static_cast<float>(height));
        if (!about) {
            fits(code_bounds(state, static_cast<float>(width), 0), static_cast<float>(width), static_cast<float>(height));
            for (int action : {edit_account, delete_account, export_account})
                fits(action_bounds(state, static_cast<float>(width), 0, action), static_cast<float>(width), static_cast<float>(height));
            Graphics measure(dc);
            FontFamily family(L"Segoe UI");
            Font font(&family, 12 * d, FontStyleRegular, UnitPixel);
            RectF text_size;
            measure.MeasureString(L"Renomear", -1, &font, PointF(0, 0), &text_size);
            require(text_size.Width <= action_bounds(state, static_cast<float>(width), 0, edit_account).Width,
                    "rename text does not fit narrow card");
        }
        paint(window, state, dc);
        if (preview) {
            SelectObject(dc, old);
            save_preview(bitmap, preview);
            SelectObject(dc, bitmap);
        }
    } catch (...) {
        SelectObject(dc, old); DeleteObject(bitmap); DeleteDC(dc); DestroyWindow(window); throw;
    }
    SelectObject(dc, old); DeleteObject(bitmap); DeleteDC(dc); DestroyWindow(window);
}
}

int wmain(int argc, wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    GdiplusStartupInput input;
    ULONG_PTR token = 0;
    if (GdiplusStartup(&token, &input, nullptr) != Ok) return 1;
    int result = 0;
    try {
        for (UINT dpi : {96u, 120u, 144u, 168u, 192u})
            for (int width : {224, 240, 320})
                for (bool about : {false, true}) render(dpi, width, about);
        if (argc > 1) render(168, 240, false, argv[1]);
        std::puts("PASS: compact controls, text and About page fit at 100/125/150/175/200 percent DPI");
    } catch (const std::exception& error) { std::printf("FAIL: %s\n", error.what()); result = 1; }
    GdiplusShutdown(token);
    return result;
}
