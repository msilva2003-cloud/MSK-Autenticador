#include "clipboard_import.h"

#include <cstring>
#include <optional>

namespace clipboard_import {
namespace {

constexpr std::size_t max_bytes = 128 * 1024 * 1024;
struct Blob { bool dib; std::vector<std::uint8_t> bytes; };
struct Snapshot {
    std::vector<Blob> blobs;
    HBITMAP bitmap = nullptr;
    ~Snapshot() {
        for (auto& blob : blobs) auth::wipe(blob.bytes);
        if (bitmap) DeleteObject(bitmap);
    }
};
struct ClipboardLock {
    explicit ClipboardLock(HWND owner) { if (!OpenClipboard(owner)) throw Error(ErrorKind::Busy); }
    ~ClipboardLock() { CloseClipboard(); }
};
struct GlobalView {
    HGLOBAL handle;
    void* data;
    explicit GlobalView(HANDLE value) : handle(static_cast<HGLOBAL>(value)), data(GlobalLock(handle)) {}
    ~GlobalView() { if (data) GlobalUnlock(handle); }
};

} // namespace

std::vector<auth::Account> read(HWND owner) {
    Snapshot snapshot;
    {
        ClipboardLock lock(owner);
        const UINT formats[] = {RegisterClipboardFormatW(L"PNG"),
                                RegisterClipboardFormatW(L"image/png"), CF_DIBV5, CF_DIB};
        std::size_t total = 0;
        for (UINT format : formats) {
            if (!format || !IsClipboardFormatAvailable(format)) continue;
            HANDLE handle = GetClipboardData(format);
            if (!handle) continue;
            const SIZE_T size = GlobalSize(handle);
            if (!size || size > max_bytes - total) continue;
            GlobalView view(handle);
            if (!view.data) continue;
            snapshot.blobs.push_back(Blob{format == CF_DIB || format == CF_DIBV5, {}});
            auto& bytes = snapshot.blobs.back().bytes;
            bytes.resize(size);
            std::memcpy(bytes.data(), view.data, size);
            total += size;
        }
        if (IsClipboardFormatAvailable(CF_BITMAP)) {
            HBITMAP original = static_cast<HBITMAP>(GetClipboardData(CF_BITMAP));
            BITMAP info{};
            if (original && GetObjectW(original, sizeof(info), &info) && info.bmWidth > 0 && info.bmHeight > 0 &&
                static_cast<std::uint64_t>(info.bmWidth) * info.bmHeight <= 25'000'000)
                snapshot.bitmap = static_cast<HBITMAP>(CopyImage(original, IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION));
        }
    } // Decode only after releasing the shared Windows clipboard.
    std::optional<auth::QrErrorKind> qr_error;
    for (const auto& blob : snapshot.blobs) {
        try { return blob.dib ? auth::read_qr_dib(blob.bytes) : auth::read_qr_encoded(blob.bytes); }
        catch (const auth::QrError& error) {
            if (!qr_error || error.kind != auth::QrErrorKind::Unreadable) qr_error = error.kind;
        } catch (const std::runtime_error&) { /* Try another image representation. */ }
    }
    if (snapshot.bitmap) {
        try { return auth::read_qr_bitmap(snapshot.bitmap); }
        catch (const auth::QrError& error) { if (!qr_error) qr_error = error.kind; }
        catch (const std::runtime_error&) {}
    }
    if (qr_error) throw auth::QrError(*qr_error);
    throw Error(snapshot.blobs.empty() && !snapshot.bitmap ? ErrorKind::NoImage : ErrorKind::InvalidImage);
}

} // namespace clipboard_import
