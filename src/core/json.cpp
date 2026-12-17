// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// Central JSON boundary implementation. All nlohmann/json exceptions are
// translated to rtx::Result here; call sites never see a JSON exception.

#include "rtx/json.h"

#include <cmath>
#include <cstddef>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace rtx::json {

Result<Json> parseJson(std::string_view text) {
    // Parser-callback state. Kept as locals so the boundary adds no named type.
    // nlohmann's callback contract: returning false discards the value, it does
    // not abort the parse, so the first violation is recorded and the document
    // is rejected after parsing.
    std::size_t depth = 0;
    std::vector<std::set<std::string>> key_stack;
    std::string violation;

    const auto reject = [&violation](std::string message) {
        if (violation.empty()) {
            violation = std::move(message);
        }
        return false;
    };

    const auto callback = [&](int, Json::parse_event_t event, Json& parsed) -> bool {
        switch (event) {
            case Json::parse_event_t::object_start:
                if (depth == kMaxNestingDepth) {
                    return reject("JSON nesting exceeds " + std::to_string(kMaxNestingDepth) +
                                  " levels");
                }
                ++depth;
                key_stack.emplace_back();
                return true;
            case Json::parse_event_t::array_start:
                if (depth == kMaxNestingDepth) {
                    return reject("JSON nesting exceeds " + std::to_string(kMaxNestingDepth) +
                                  " levels");
                }
                ++depth;
                return true;
            case Json::parse_event_t::object_end:
                --depth;
                key_stack.pop_back();
                return true;
            case Json::parse_event_t::array_end:
                --depth;
                return true;
            case Json::parse_event_t::key: {
                const auto& key = parsed.get_ref<const std::string&>();
                if (!key_stack.back().insert(key).second) {
                    return reject("duplicate object key: " + key);
                }
                return true;
            }
            case Json::parse_event_t::value:
                // The lexer demotes integer literals that overflow uint64/int64
                // to double; reject anything outside the 64-bit integer envelope
                // (and any non-finite value) so no number silently loses range.
                if (parsed.is_number_float()) {
                    const double number = parsed.get<double>();
                    if (!std::isfinite(number) || number >= 18446744073709551616.0 ||
                        number <= -9223372036854775808.0) {
                        return reject("JSON number overflow");
                    }
                }
                return true;
        }
        return true;
    };

    try {
        const Json value = Json::parse(text.begin(), text.end(), callback);
        if (!violation.empty()) {
            return err(ErrorCode::InvalidArgument, violation);
        }
        return value;
    } catch (const ::nlohmann::json::exception& exception) {
        return err(ErrorCode::InvalidArgument,
                   violation.empty() ? std::string("JSON parse failed") : violation,
                   exception.what());
    }
}

Result<std::string> dumpJson(const Json& value) {
    try {
        return value.dump(-1, ' ', false, Json::error_handler_t::strict);
    } catch (const ::nlohmann::json::exception& exception) {
        return err(ErrorCode::InvalidArgument, "JSON serialization failed", exception.what());
    }
}

}  // namespace rtx::json
