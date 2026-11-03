#pragma once

#include "authenticator.h"

namespace clipboard_import {

enum class ErrorKind { Busy, NoImage, InvalidImage };
struct Error : std::runtime_error {
    ErrorKind kind;
    explicit Error(ErrorKind value) : std::runtime_error("Clipboard image unavailable"), kind(value) {}
};

std::vector<auth::Account> read(HWND owner);

} // namespace clipboard_import
