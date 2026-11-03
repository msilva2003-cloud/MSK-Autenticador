#pragma once

#include <windows.h>
#include <string>

namespace ui {

bool confirm_update(HWND owner, const std::wstring& version);
bool prompt_account_name(HWND owner, std::wstring& name);

} // namespace ui
