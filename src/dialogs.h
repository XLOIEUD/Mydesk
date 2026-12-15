#pragma once

#include <windows.h>
#include <string>

namespace mydesk {

// Simple modern Win32 input dialog (single field)
bool ShowInputDialog(HWND parent,
                     const std::wstring& title,
                     const std::wstring& prompt,
                     std::wstring& inOutValue,
                     bool darkTheme);

// Two-field input dialog for adding URL shortcut
bool ShowUrlDialog(HWND parent,
                   std::wstring& outName,
                   std::wstring& outUrl,
                   bool darkTheme);

} // namespace mydesk
