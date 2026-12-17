// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// Central JSON boundary: the single parse/serialize entry point for CineRTX.
// Built on nlohmann/json; every exception is converted to rtx::Result here.

#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

#include "rtx/status.h"

namespace rtx::json {

using Json = ::nlohmann::json;

// Maximum number of nested arrays/objects accepted by parseJson. CineRTX JSON
// payloads are flat control-plane documents (profiles, NLE projects, WebUI
// state), so 128 levels is far beyond any legitimate shape while still
// bounding the parser's recursion well below the 4 MiB HTTP body limit.
inline constexpr std::size_t kMaxNestingDepth = 128;

// Parses `text` as strict RFC 8259 JSON. This is the only place JSON is parsed;
// the policy below is enforced centrally rather than at call sites:
//
//   malformed / truncated / empty document -> Error{InvalidArgument}
//   duplicate object keys                  -> Error{InvalidArgument}
//   invalid UTF-8 in strings               -> Error{InvalidArgument}
//   nesting deeper than kMaxNestingDepth   -> Error{InvalidArgument}
//   comments and trailing commas          -> Error{InvalidArgument}
//   numeric overflow / non-finite number  -> Error{InvalidArgument}
//
// The 4 MiB request-body cap remains an HTTP-boundary concern, not this one.
[[nodiscard]] Result<Json> parseJson(std::string_view text);

// Serializes `value` as compact JSON with strict UTF-8 validation. Invalid
// UTF-8 stored in a string is reported as Error{InvalidArgument}; it is never
// silently replaced.
[[nodiscard]] Result<std::string> dumpJson(const Json& value);

}  // namespace rtx::json
