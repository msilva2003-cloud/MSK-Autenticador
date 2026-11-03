#pragma once

#include <cstdint>
#include <string>
#include <span>
#include <stdexcept>
#include <vector>
#include <windows.h>

namespace auth {

enum class QrErrorKind { Unreadable, NotTotp, Multiple, InvalidData };
struct QrError : std::runtime_error {
    QrErrorKind kind;
    explicit QrError(QrErrorKind value) : std::runtime_error("QR import failed"), kind(value) {}
};

struct Account {
    std::wstring name;
    std::wstring issuer;
    std::vector<std::uint8_t> secret;
    std::wstring algorithm = L"SHA1";
    int digits = 6;
    int period = 30;

    Account() = default;
    Account(const Account&) = delete;
    Account& operator=(const Account&) = delete;
    Account(Account&&) noexcept = default;
    Account& operator=(Account&&) noexcept = default;
    ~Account();
};

std::wstring vault_path();
std::vector<Account> load_vault();
void save_vault(const std::vector<Account>& accounts);
std::vector<Account> read_qr_image(const std::wstring& path);
std::vector<Account> read_qr_bitmap(HBITMAP bitmap);
std::vector<Account> read_qr_encoded(std::span<const std::uint8_t> bytes);
std::vector<Account> read_qr_dib(std::span<const std::uint8_t> bytes);
std::vector<Account> read_qr_pixels(const std::uint8_t* pixels, int width, int height);
std::wstring totp(const Account& account, std::int64_t unix_seconds);
void wipe(std::vector<std::uint8_t>& data) noexcept;

} // namespace auth
