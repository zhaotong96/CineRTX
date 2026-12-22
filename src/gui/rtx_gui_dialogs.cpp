// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "rtx_gui_internal.h"

#include "rtx/raii_owners.h"
#include "rtx/sys_dynload.h"

#include <cwchar>
#include <shobjidl.h>

namespace rtx::gui {

namespace {

void appendFileFilter(const rtx::LanguageState& language, std::wstring& filter,
                      rtx::StrId label_id, const wchar_t* pattern) {
    filter.append(rtx::trW(language, label_id));
    filter.push_back(L'\0');
    filter.append(pattern);
    filter.push_back(L'\0');
}

}  // namespace

std::wstring makeMediaFilter(const rtx::LanguageState& language) {
    std::wstring filter;
    appendFileFilter(language, filter, rtx::StrId::GuiFilterSupportedMedia,
                     L"*.mp4;*.mkv;*.mov;*.webm;*.avi;*.ts;*.m2ts;*.flv;*.mxf;*.wmv;*.asf;*.mpg;*.mpeg;*.vob;*.rmvb;*.ivf");
    appendFileFilter(language, filter, rtx::StrId::GuiFilterAllFiles, L"*.*");
    filter.push_back(L'\0');
    return filter;
}

std::vector<std::filesystem::path> runComFileDialog(HWND hwnd, const wchar_t* filter,
                                                    bool save, bool multi) {
    std::vector<std::filesystem::path> results;
    std::unique_ptr<void, rtx::FnDeleter<&rtx::sys::coUninitializeGuard>> com;
    if (SUCCEEDED(rtx::sys::coInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))) {
        com.reset(reinterpret_cast<void*>(1));
    }
    std::vector<COMDLG_FILTERSPEC> specs;
    if (filter != nullptr) {
        const wchar_t* cur = filter;
        while (*cur != L'\0') {
            const wchar_t* label = cur;
            cur += std::wcslen(cur) + 1;
            if (*cur == L'\0') break;
            const wchar_t* pattern = cur;
            cur += std::wcslen(cur) + 1;
            specs.push_back(COMDLG_FILTERSPEC{label, pattern});
        }
    }
    auto collectItem = [&](IShellItem* item) {
        if (item == nullptr) return;
        PWSTR raw_path = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &raw_path)) && raw_path != nullptr) {
            results.emplace_back(raw_path);
            rtx::sys::coTaskMemFree(raw_path);
        }
    };
    if (save) {
        IFileSaveDialog* raw = nullptr;
        if (FAILED(rtx::sys::coCreateInstance(__uuidof(FileSaveDialog), nullptr, CLSCTX_INPROC_SERVER,
                                              __uuidof(IFileSaveDialog), reinterpret_cast<void**>(&raw)))) {
            return results;
        }
        rtx::ComPtr<IFileSaveDialog> dlg(raw);
        DWORD opts = 0;
        if (SUCCEEDED(dlg->GetOptions(&opts))) {
            (void)dlg->SetOptions(opts | FOS_OVERWRITEPROMPT | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM);
        }
        if (!specs.empty()) (void)dlg->SetFileTypes(static_cast<UINT>(specs.size()), specs.data());
        if (SUCCEEDED(dlg->Show(hwnd))) {
            IShellItem* raw_item = nullptr;
            if (SUCCEEDED(dlg->GetResult(&raw_item)) && raw_item != nullptr) {
                rtx::ComPtr<IShellItem> item(raw_item);
                collectItem(item.get());
            }
        }
        return results;
    }
    IFileOpenDialog* raw = nullptr;
    if (FAILED(rtx::sys::coCreateInstance(__uuidof(FileOpenDialog), nullptr, CLSCTX_INPROC_SERVER,
                                          __uuidof(IFileOpenDialog), reinterpret_cast<void**>(&raw)))) {
        return results;
    }
    rtx::ComPtr<IFileOpenDialog> dlg(raw);
    DWORD opts = 0;
    if (SUCCEEDED(dlg->GetOptions(&opts))) {
        DWORD extra = FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM;
        if (multi) extra |= FOS_ALLOWMULTISELECT;
        (void)dlg->SetOptions(opts | extra);
    }
    if (!specs.empty()) (void)dlg->SetFileTypes(static_cast<UINT>(specs.size()), specs.data());
    if (SUCCEEDED(dlg->Show(hwnd))) {
        if (multi) {
            IShellItemArray* raw_arr = nullptr;
            if (SUCCEEDED(dlg->GetResults(&raw_arr)) && raw_arr != nullptr) {
                rtx::ComPtr<IShellItemArray> arr(raw_arr);
                DWORD count = 0;
                if (SUCCEEDED(arr->GetCount(&count))) {
                    for (DWORD i = 0; i < count; ++i) {
                        IShellItem* raw_item = nullptr;
                        if (SUCCEEDED(arr->GetItemAt(i, &raw_item)) && raw_item != nullptr) {
                            rtx::ComPtr<IShellItem> item(raw_item);
                            collectItem(item.get());
                        }
                    }
                }
            }
        } else {
            IShellItem* raw_item = nullptr;
            if (SUCCEEDED(dlg->GetResult(&raw_item)) && raw_item != nullptr) {
                rtx::ComPtr<IShellItem> item(raw_item);
                collectItem(item.get());
            }
        }
    }
    return results;
}

void onBrowse(HWND hwnd, const BrowseSpec& spec) {
    const auto& [btn_id, ctrl, filter_id, pattern, save, probe] = spec;
    (void)btn_id;
    std::wstring filter;
    const rtx::LanguageState& language = rtx::gui::requireApp(hwnd).language;
    if (filter_id == rtx::StrId::GuiFilterSupportedMedia) {
        appendFileFilter(language, filter, filter_id, pattern);
        appendFileFilter(language, filter, rtx::StrId::GuiFilterAllFiles, L"*.*");
    } else if (filter_id == rtx::StrId::GuiFilterMp4) {
        appendFileFilter(language, filter, rtx::StrId::GuiFilterMp4, L"*.mp4");
        appendFileFilter(language, filter, rtx::StrId::GuiFilterMatroska, L"*.mkv");
        appendFileFilter(language, filter, rtx::StrId::GuiFilterAllFiles, L"*.*");
    } else {
        appendFileFilter(language, filter, filter_id, pattern);
        appendFileFilter(language, filter, rtx::StrId::GuiFilterAllFiles, L"*.*");
    }
    filter.push_back(L'\0');
    const auto chosen = runComFileDialog(hwnd, filter.c_str(), save, false);
    if (chosen.empty()) {
        return;
    }
    const std::wstring fileName = chosen.front().wstring();
    rtx::sys::setDlgItemTextW(hwnd, ctrl, fileName.c_str());
    if (ctrl == IDC_EDT_INPUT) {
        rtx::sys::setDlgItemTextW(hwnd, IDC_EDT_OUTPUT, L"");
        autoFillOutputPath(hwnd);
    }
    if (probe) {
        applyProbedMedia(hwnd, chosen.front());
        if (rtx::gui::requireApp(hwnd).workspace != rtx::gui::WorkspaceMode::Encoder) {
            if (startPlaybackSession(hwnd, chosen.front())) {
                setBorderlessFullscreen(hwnd, true);
                rtx::sys::invalidateRect(rtx::sys::getDlgItem(hwnd, IDC_BTN_PLAYER_PLAY), nullptr, FALSE);
            }
        }
    }
}

}  // namespace rtx::gui
