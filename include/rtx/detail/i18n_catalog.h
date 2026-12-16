// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#pragma once

#include "rtx/i18n.h"

namespace rtx::detail {

// Definitions are generated from locales/*.json in the build directory.
extern const wchar_t* const kTableW[static_cast<size_t>(Language::Count)][kStrIdCount];
extern const char* const kLocaleTags[static_cast<size_t>(Language::Count)];
extern const char* const kLanguageTokens[static_cast<size_t>(Language::Count)];
extern const char* const kStrIdNames[kStrIdCount];

}  // namespace rtx::detail
