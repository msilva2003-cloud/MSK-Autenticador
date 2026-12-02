// Exercise the exact CF_DIB image generated for copying, without accessing the
// user's clipboard, vault, or network. Every account here is fictitious.
#include <windows.h>
#include <objbase.h>
#include <cstdio>

namespace {
bool clipboard_available = true;
bool accepts_image = true;
UINT copied_format = 0;
HANDLE copied_image = nullptr;
int cleared = 0;
BOOL test_open(HWND) { return clipboard_available; }
BOOL test_empty() { ++cleared; return TRUE; }
HANDLE test_set(UINT format, HANDLE image) {
    if (!accepts_image) return nullptr;
    copied_format = format;
    copied_image = image;
    return image;
}
BOOL test_close() { return TRUE; }
}

// Substitute only the OS clipboard boundary. Run the production copy path while
// preserving all formats and contents currently on the user's actual clipboard.
#define OpenClipboard test_open
#define EmptyClipboard test_empty
#define SetClipboardData test_set
#define CloseClipboard test_close
#include "../src/qr_export.cpp"
#undef OpenClipboard
#undef EmptyClipboard
#undef SetClipboardData
#undef CloseClipboard

namespace {
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

void round_trip(int key_size, int digits, const wchar_t* algorithm, bool with_issuer) {
    auth::Account account;
    account.name = L"pessoa+teste@exemplo.invalid";
    if (with_issuer) account.issuer = L"Instituição & Testes";
    account.secret.assign(key_size, 0x37);
    account.digits = digits;
    account.algorithm = algorithm;
    auto data = qr_export::uri(account);
    const auto barcode = ZXing::CreateBarcodeFromText(data,
        ZXing::CreatorOptions(ZXing::BarcodeFormat::QRCode));
    SecureZeroMemory(data.data(), data.size());
    const auto matrix = ZXing::WriteBarcodeToImage(barcode);
    copied_image = nullptr;
    require(qr_export::copy_qr(nullptr, matrix), "copy action failed");
    require(copied_format == CF_DIB && copied_image, "copy did not publish a bitmap");
    HGLOBAL memory = copied_image;
    auto* header = static_cast<BITMAPINFOHEADER*>(GlobalLock(memory));
    require(header != nullptr, "could not read copied image");
    try {
        require(header->biWidth >= 512 && header->biWidth == header->biHeight,
                "QR image size is unsuitable for pasting");
        require(header->biBitCount == 32 && header->biCompression == BI_RGB,
                "unsupported clipboard bitmap format");
        require(header->biWidth % matrix.width() == 0, "QR modules were resampled");
        const auto image = std::span<const std::uint8_t>(
            reinterpret_cast<const std::uint8_t*>(header), GlobalSize(memory));
        const auto imported = auth::read_qr_dib(image);
        require(imported.size() == 1, "copy did not contain exactly one account");
        require(imported[0].secret == account.secret, "copied QR changed the key");
        require(imported[0].issuer == account.issuer, "copied QR changed the issuer");
        require(imported[0].name == (with_issuer ? account.issuer + L":" : L"") + account.name,
                "copied QR changed the account label");
        require(imported[0].digits == digits && imported[0].algorithm == algorithm &&
                imported[0].period == account.period, "copied QR changed TOTP parameters");
        for (auto time : {59LL, 1234567890LL})
            require(auth::totp(imported[0], time) == auth::totp(account, time),
                    "pasted QR generates a different code");
    } catch (...) {
        SecureZeroMemory(header, GlobalSize(memory));
        GlobalUnlock(memory);
        GlobalFree(memory);
        throw;
    }
    SecureZeroMemory(header, GlobalSize(memory));
    GlobalUnlock(memory);
    GlobalFree(memory);
    copied_image = nullptr;

    const int before = cleared;
    clipboard_available = false;
    require(!qr_export::copy_qr(nullptr, matrix) && cleared == before,
            "busy clipboard was cleared or reported as copied");
    clipboard_available = true;
    accepts_image = false;
    require(!qr_export::copy_qr(nullptr, matrix) && !copied_image,
            "clipboard failure was reported as copied");
    accepts_image = true;
}
}

int wmain() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    int result = 0;
    try {
        round_trip(8, 6, L"SHA1", false);
        round_trip(20, 6, L"SHA1", true);
        round_trip(32, 8, L"SHA256", true);
        round_trip(256, 8, L"SHA512", true);
        bool rejected = false;
        try { ZXing::Image empty; qr_export::qr_dib(empty); }
        catch (const std::runtime_error&) { rejected = true; }
        require(rejected, "empty QR image was accepted");
        std::puts("PASS: copied QR images import one account with identical key and TOTP codes");
    } catch (const std::exception& error) {
        std::printf("FAIL: %s\n", error.what());
        result = 1;
    }
    CoUninitialize();
    return result;
}
