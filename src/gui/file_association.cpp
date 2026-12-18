// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "file_association.h"

#include <filesystem>
#include <string>

#include "rtx/sys_dynload.h"

namespace rtx::gui {
namespace {

[[nodiscard]] bool createUserKey(const std::wstring& subkey, HKEY& out) {
    return sys::regCreateKeyExW(HKEY_CURRENT_USER, subkey.c_str(), &out) == ERROR_SUCCESS;
}

// An empty name addresses the key's default value.
[[nodiscard]] bool setStringValue(HKEY key, std::wstring_view name, std::wstring_view data) {
    const std::wstring nameZ(name);
    const std::wstring dataZ(data);
    const auto bytes = static_cast<DWORD>((dataZ.size() + 1) * sizeof(wchar_t));
    return sys::regSetValueExW(key, nameZ.c_str(), REG_SZ, reinterpret_cast<const BYTE*>(dataZ.c_str()), bytes) ==
           ERROR_SUCCESS;
}

}  // namespace

bool registerOpenWithCandidates(std::wstring_view applicationsRoot, std::wstring_view exePath,
                                std::span<const std::wstring_view> extensions) {
    const std::wstring exeName = std::filesystem::path(exePath).filename().wstring();
    if (exeName.empty()) {
        return false;
    }
    const std::wstring appKey = std::wstring(applicationsRoot) + L"\\" + exeName;

    HKEY key = nullptr;
    bool ok = createUserKey(appKey + L"\\shell\\open\\command", key);
    if (ok) {
        const std::wstring command = L"\"" + std::wstring(exePath) + L"\" \"%1\"";
        ok = setStringValue(key, L"", command);
        sys::regCloseKey(key);
    }

    if (ok) {
        ok = createUserKey(appKey + L"\\SupportedTypes", key);
    }
    if (ok) {
        for (const std::wstring_view ext : extensions) {
            if (!setStringValue(key, ext, L"")) {
                ok = false;
                break;
            }
        }
        sys::regCloseKey(key);
    }
    return ok;
}

}  // namespace rtx::gui
