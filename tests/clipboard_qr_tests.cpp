#include "authenticator.h"
#include "clipboard_import.h"

#include <CreateBarcode.h>
#include <WriteBarcode.h>
#include <objbase.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <stdexcept>

namespace {

const std::string test_uri = "otpauth://totp/Clipboard%20Test?secret=JBSWY3DPEHPK3PXP&issuer=Test";

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

struct Image {
    int width;
    int height;
    std::vector<std::uint8_t> pixels;
};

Image qr_image(const std::string& uri = test_uri) {
    auto barcode = ZXing::CreateBarcodeFromText(uri, ZXing::CreatorOptions(ZXing::BarcodeFormat::QRCode));
    auto gray = ZXing::WriteBarcodeToImage(barcode, ZXing::WriterOptions().scale(5));
    Image result{gray.width(), gray.height(), {}};
    result.pixels.resize(static_cast<std::size_t>(result.width) * result.height * 4);
    for (int y = 0; y < result.height; ++y)
        for (int x = 0; x < result.width; ++x) {
            auto* pixel = result.pixels.data() + (static_cast<std::size_t>(y) * result.width + x) * 4;
            pixel[0] = pixel[1] = pixel[2] = *gray.data(x, y);
            pixel[3] = 0; // Clipboard DIBs commonly have an unused, zero alpha byte.
        }
    return result;
}

void check_accounts(const std::vector<auth::Account>& accounts) {
    require(accounts.size() == 1, "expected one test account");
    require(accounts[0].name == L"Clipboard Test", "wrong test account name");
    require(accounts[0].issuer == L"Test", "wrong test issuer");
    require(accounts[0].secret.size() == 10, "wrong test secret length");
}

void bitmap_test(bool transparent_background = false) {
    auto image = qr_image();
    if (transparent_background)
        for (std::size_t pos = 0; pos < image.pixels.size(); pos += 4) {
            const bool white = image.pixels[pos] == 255;
            image.pixels[pos] = image.pixels[pos + 1] = image.pixels[pos + 2] = 0;
            image.pixels[pos + 3] = white ? 0 : 255;
        }
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = image.width;
    info.bmiHeader.biHeight = -image.height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    require(bitmap && bits, "test bitmap unavailable");
    std::memcpy(bits, image.pixels.data(), image.pixels.size());
    try { check_accounts(auth::read_qr_bitmap(bitmap)); }
    catch (...) { DeleteObject(bitmap); throw; }
    DeleteObject(bitmap);
}

std::vector<std::uint8_t> dib_bytes(const Image& image, int bits, bool top_down, bool v5) {
    const std::size_t header_size = v5 ? sizeof(BITMAPV5HEADER) : sizeof(BITMAPINFOHEADER);
    const std::size_t stride = ((image.width * bits + 31) / 32) * 4;
    std::vector<std::uint8_t> bytes(header_size + stride * image.height);
    BITMAPV5HEADER header{};
    header.bV5Size = static_cast<DWORD>(header_size);
    header.bV5Width = image.width;
    header.bV5Height = top_down ? -image.height : image.height;
    header.bV5Planes = 1;
    header.bV5BitCount = static_cast<WORD>(bits);
    header.bV5Compression = v5 ? BI_BITFIELDS : BI_RGB;
    header.bV5RedMask = 0x00ff0000;
    header.bV5GreenMask = 0x0000ff00;
    header.bV5BlueMask = 0x000000ff;
    header.bV5AlphaMask = 0xff000000;
    header.bV5CSType = LCS_sRGB;
    std::memcpy(bytes.data(), &header, header_size);
    for (int y = 0; y < image.height; ++y) {
        auto* row = bytes.data() + header_size + (top_down ? y : image.height - y - 1) * stride;
        for (int x = 0; x < image.width; ++x)
            std::memcpy(row + x * (bits / 8), image.pixels.data() +
                        (static_cast<std::size_t>(y) * image.width + x) * 4, bits / 8);
    }
    return bytes;
}

std::vector<std::uint8_t> png_bytes(const Image& image) {
    using Microsoft::WRL::ComPtr;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    require(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                       IID_PPV_ARGS(&factory))), "WIC factory");
    require(SUCCEEDED(CreateStreamOnHGlobal(nullptr, TRUE, &stream)), "PNG stream");
    require(SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)), "PNG encoder");
    require(SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)), "PNG initialize");
    require(SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) && SUCCEEDED(frame->Initialize(nullptr)), "PNG frame");
    require(SUCCEEDED(frame->SetSize(image.width, image.height)), "PNG dimensions");
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    require(SUCCEEDED(frame->SetPixelFormat(&format)), "PNG format");
    require(SUCCEEDED(frame->WritePixels(image.height, image.width * 4,
        static_cast<UINT>(image.pixels.size()), const_cast<BYTE*>(image.pixels.data()))), "PNG pixels");
    require(SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit()), "PNG commit");
    STATSTG stat{};
    require(SUCCEEDED(stream->Stat(&stat, STATFLAG_NONAME)), "PNG size");
    HGLOBAL memory = nullptr;
    require(SUCCEEDED(GetHGlobalFromStream(stream.Get(), &memory)), "PNG memory");
    const auto* data = static_cast<const std::uint8_t*>(GlobalLock(memory));
    require(data != nullptr, "PNG lock");
    std::vector<std::uint8_t> result(data, data + stat.cbSize.QuadPart);
    GlobalUnlock(memory);
    return result;
}

template<typename Function>
void rejects(Function function) {
    bool rejected = false;
    try { function(); } catch (const std::runtime_error&) { rejected = true; }
    require(rejected, "malformed input was accepted");
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    int result = 0;
    try {
        if (argc == 2) {
            const auto accounts = std::wcscmp(argv[1], L"--clipboard") == 0
                ? clipboard_import::read(nullptr) : auth::read_qr_image(argv[1]);
            std::printf("VALID_TOTP_ACCOUNTS=%zu (contents omitted)\n", accounts.size());
            CoUninitialize();
            return 0;
        }
        bitmap_test();
        std::puts("PASS: clipboard bitmap with zero alpha");
        bitmap_test(true);
        std::puts("PASS: clipboard QR with transparent background");
        auto image = qr_image();
        for (bool top_down : {false, true}) {
            check_accounts(auth::read_qr_dib(dib_bytes(image, 24, top_down, false)));
            check_accounts(auth::read_qr_dib(dib_bytes(image, 32, top_down, false)));
            check_accounts(auth::read_qr_dib(dib_bytes(image, 32, top_down, true)));
        }
        std::puts("PASS: DIB 24/32 and DIBV5, both row orientations");
        for (std::size_t pos = 0; pos < image.pixels.size(); pos += 4) {
            const bool white = image.pixels[pos] == 255;
            image.pixels[pos] = image.pixels[pos + 1] = image.pixels[pos + 2] = 0;
            image.pixels[pos + 3] = white ? 0 : 255;
        }
        check_accounts(auth::read_qr_encoded(png_bytes(image)));
        std::puts("PASS: in-memory PNG with transparent background");
        check_accounts(auth::read_qr_dib(dib_bytes(image, 32, true, true)));
        std::puts("PASS: transparent DIBV5");
        auto malformed = dib_bytes(qr_image(), 24, false, false);
        malformed.resize(sizeof(BITMAPINFOHEADER) + 1);
        rejects([&] { auth::read_qr_dib(malformed); });
        BITMAPINFOHEADER huge{};
        huge.biSize = sizeof(huge); huge.biWidth = LONG_MAX; huge.biHeight = LONG_MIN;
        huge.biPlanes = 1; huge.biBitCount = 32;
        malformed.resize(sizeof(huge)); std::memcpy(malformed.data(), &huge, sizeof(huge));
        rejects([&] { auth::read_qr_dib(malformed); });
        rejects([&] { auth::read_qr_encoded(malformed); });
        std::puts("PASS: truncated images and oversized headers rejected");
        auto other = qr_image("https://example.org/");
        try {
            auth::read_qr_pixels(other.pixels.data(), other.width, other.height);
            throw std::runtime_error("non-TOTP QR accepted");
        } catch (const auth::QrError& error) {
            require(error.kind == auth::QrErrorKind::NotTotp, "wrong unsupported QR error");
        }
        std::fill(other.pixels.begin(), other.pixels.end(), std::uint8_t{255});
        try {
            auth::read_qr_pixels(other.pixels.data(), other.width, other.height);
            throw std::runtime_error("blank image accepted");
        } catch (const auth::QrError& error) {
            require(error.kind == auth::QrErrorKind::Unreadable, "wrong unreadable image error");
        }
        std::puts("PASS: unsupported QR and unreadable image distinguished");
    } catch (const clipboard_import::Error& error) {
        std::printf("CLIPBOARD_IMAGE_UNAVAILABLE kind=%d (contents omitted)\n", static_cast<int>(error.kind));
        result = 1;
    } catch (const std::exception& error) {
        std::printf("FAIL: %s\n", error.what());
        result = 1;
    }
    CoUninitialize();
    return result;
}
