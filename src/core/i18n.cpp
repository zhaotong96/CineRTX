// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// Runtime access to the configure-time generated static localisation tables.

#include "rtx/json.h"
#include "rtx/logger.h"
#include "rtx/string_utils.h"
#include "rtx/detail/i18n_catalog.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <algorithm>
#include <format>
#include <array>
#include <atomic>
#include <cstddef>
#include <limits>
#include <cstdio>
#include <string>
#include <string_view>

namespace rtx {
namespace {

static_assert(std::size(detail::kTableW) == static_cast<size_t>(Language::Count),
              "i18n catalogue row count must match Language");
static_assert(std::size(detail::kTableW[0]) == kStrIdCount,
              "i18n catalogue column count must match StrId");
static_assert(std::size(detail::kLocaleTags) == static_cast<size_t>(Language::Count),
              "i18n locale tag table must match Language");
static_assert(std::size(detail::kLanguageTokens) == static_cast<size_t>(Language::Count),
              "i18n language token table must match Language");
static_assert(std::size(detail::kStrIdNames) == kStrIdCount,
              "i18n identifier table size mismatch");
// Language::Count is a sentinel, so magic_enum reflects one more enumerator
// than there are locale rows.
static_assert(magic_enum::enum_count<Language>() == std::size(detail::kLocaleTags) + 1 &&
                  magic_enum::enum_count<Language>() == std::size(detail::kLanguageTokens) + 1,
              "i18n locale tables must cover every Language enumerator (Count excluded)");

void appendCodePoint(std::string& out, uint32_t code_point) {
    if (code_point <= 0x7F) {
        out.push_back(static_cast<char>(code_point));
    } else if (code_point <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | (code_point >> 6)));
        out.push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
    } else if (code_point <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | (code_point >> 12)));
        out.push_back(static_cast<char>(0x80 | ((code_point >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (code_point >> 18)));
        out.push_back(static_cast<char>(0x80 | ((code_point >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((code_point >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (code_point & 0x3F)));
    }
}
std::string toUtf8(const wchar_t* text) {
    std::string out;
    if (text == nullptr) {
        return out;
    }
    out.reserve(64);
    for (size_t index = 0; text[index] != L'\0'; ++index) {
        uint32_t code_point = static_cast<uint32_t>(text[index]);
        if constexpr (sizeof(wchar_t) == 2) {
            if (code_point >= 0xD800 && code_point <= 0xDBFF) {
                const uint32_t low = static_cast<uint32_t>(text[index + 1]);
                if (low >= 0xDC00 && low <= 0xDFFF) {
                    code_point = 0x10000 + ((code_point - 0xD800) << 10) + (low - 0xDC00);
                    ++index;
                } else {
                    code_point = 0xFFFD;
                }
            }
        }
        appendCodePoint(out, code_point);
    }
    return out;
}

}  // namespace

// Maps the Windows UI locale onto the catalogue; unknown locales fall back to English.
Language detectSystemLanguage() noexcept {
#if defined(_WIN32)
    wchar_t locale_name[LOCALE_NAME_MAX_LENGTH] = {};
    if (GetUserDefaultLocaleName(locale_name, LOCALE_NAME_MAX_LENGTH) > 0) {
        const auto parsed = parseLanguage(toUtf8(locale_name));
        if (parsed.has_value()) {
            return parsed.value();
        }
    }
    return Language::En;
#else
    return Language::En;
#endif
}

LanguageState makeLanguageState() noexcept {
    return LanguageState{detectSystemLanguage()};
}

Language currentLanguage(const LanguageState& state) noexcept {
    return state.load(std::memory_order_relaxed);
}

void setLanguage(LanguageState& state, Language language) noexcept {
    if (static_cast<size_t>(language) < static_cast<size_t>(Language::Count)) {
        state.store(language, std::memory_order_relaxed);
    }
}
Language toggleLanguage(LanguageState& state) noexcept {
    const size_t count = static_cast<size_t>(Language::Count);
    const size_t next = (static_cast<size_t>(currentLanguage(state)) + 1) % count;
    const Language language = static_cast<Language>(next);
    setLanguage(state, language);
    return language;
}
const char* languageTag(Language language) noexcept {
    const size_t index = static_cast<size_t>(language);
    return index < static_cast<size_t>(Language::Count) ? detail::kLanguageTokens[index] : "en";
}
Result<Language> parseLanguage(std::string_view tag) {
    std::string lowered;
    lowered.reserve(tag.size());
    for (char c : tag) {
        lowered.push_back(static_cast<char>(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c));
    }
    if (lowered.empty()) {
        return Language::En;
    }
    const size_t count = static_cast<size_t>(Language::Count);
    for (size_t index = 0; index < count; ++index) {
        if (lowered == detail::kLanguageTokens[index]) {
            return static_cast<Language>(index);
        }
        std::string_view full(detail::kLocaleTags[index]);
        if (lowered.size() == full.size()) {
            bool equal = true;
            for (size_t i = 0; i < full.size() && equal; ++i) {
                const char f = full[i];
                equal = lowered[i] == (f >= 'A' && f <= 'Z' ? f + ('a' - 'A') : f);
            }
            if (equal) {
                return static_cast<Language>(index);
            }
        }
    }
    // Legacy aliases kept from the bilingual era.
    if (lowered == "english") {
        return Language::En;
    }
    if (lowered == "chinese" || lowered == "cn" || lowered == "chs") {
        return Language::Zh;
    }
    return err(ErrorCode::InvalidArgument, "unknown language tag",
               std::string(tag));
}
std::wstring_view trWView(const LanguageState& state, StrId id) noexcept {
    return trW(state, id);
}
std::string_view strIdNameView(StrId id) noexcept {
    const size_t index = static_cast<size_t>(id);
    if (index >= kStrIdCount) {
        return "Unknown";
    }
    return detail::kStrIdNames[index];
}
const wchar_t* trW(const LanguageState& state, StrId id) noexcept {
    const size_t index = static_cast<size_t>(id);
    if (index >= kStrIdCount) {
        return L"";
    }
    const size_t language = static_cast<size_t>(currentLanguage(state));
    const wchar_t* text = detail::kTableW[language][index];
    return text != nullptr ? text : L"";
}
std::string tr(const LanguageState& state, StrId id) { return toUtf8(trW(state, id)); }

std::string trForLanguage(Language language, StrId id) {
    const size_t index = static_cast<size_t>(id);
    const size_t lang_idx = static_cast<size_t>(language);
    if (index >= kStrIdCount || lang_idx >= static_cast<size_t>(Language::Count)) {
        return {};
    }
    return toUtf8(detail::kTableW[lang_idx][index]);
}
const char* strIdName(StrId id) noexcept {
    const size_t index = static_cast<size_t>(id);
    return index < kStrIdCount ? detail::kStrIdNames[index] : "Unknown";
}
StrId strIdForError(ErrorCode code) noexcept {
    switch (code) {
        case ErrorCode::InvalidArgument:
        case ErrorCode::Unsupported:
        case ErrorCode::Config:
        case ErrorCode::State:
            return StrId::ErrorInvalidArgument;
        case ErrorCode::Io:
        case ErrorCode::NotFound:
            return StrId::ErrorIo;
        case ErrorCode::OutOfMemory:
            return StrId::ErrorOutOfMemory;
        case ErrorCode::DeviceLost:
        case ErrorCode::ArchUnsupported:
        case ErrorCode::DriverTooOld:
            return StrId::ErrorDeviceLost;
        default:
            return StrId::StatusFailed;
    }
}
std::string exportI18nJson() {
    rtx::json::Json out = rtx::json::Json::object();
    const size_t language_count = static_cast<size_t>(Language::Count);
    for (size_t language_index = 0; language_index < language_count; ++language_index) {
        const Language language = static_cast<Language>(language_index);
        rtx::json::Json entries = rtx::json::Json::object();
        for (size_t i = 0; i < kStrIdCount; ++i) {
            const StrId id = static_cast<StrId>(i);
            entries[std::string(strIdName(id))] = trForLanguage(language, id);
        }
        out[std::string(languageTag(language))] = std::move(entries);
    }
    return rtx::json::dumpJson(out).value_or("{}");
}

std::string_view formatI18nTemplate(
    std::string_view tmpl,
    std::span<const std::pair<std::string_view, std::string_view>> args,
    char* out_buf,
    size_t out_cap) noexcept {
    if (!out_buf || out_cap == 0u) return {};
    out_buf[0] = '\0';

    const auto valid_name = [](std::string_view name) noexcept {
        if (name.empty() || name.front() < 'a' || name.front() > 'z') return false;
        for (char c : name) {
            if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
        }
        return true;
    };
    const auto find_arg = [&](std::string_view name) noexcept -> size_t {
        for (size_t index = 0; index < args.size(); ++index) {
            if (args[index].first == name) return index;
        }
        return args.size();
    };
    const auto fail = [&]() noexcept -> std::string_view {
        out_buf[0] = '\0';
        return {};
    };

    for (size_t i = 0; i < args.size(); ++i) {
        if (!valid_name(args[i].first)) return fail();
        for (size_t j = i + 1; j < args.size(); ++j) {
            if (args[i].first == args[j].first) return fail();
        }
    }

    // First pass validates exact argument use and computes the full output size.
    size_t required = 0;
    for (size_t i = 0; i < tmpl.size();) {
        size_t addition = 1;
        if (tmpl[i] == '{') {
            if (i + 1 < tmpl.size() && tmpl[i + 1] == '{') {
                i += 2;
            } else {
                const size_t close = tmpl.find('}', i + 1);
                if (close == std::string_view::npos) return fail();
                const std::string_view name = tmpl.substr(i + 1, close - i - 1);
                if (!valid_name(name)) return fail();
                const size_t arg_index = find_arg(name);
                if (arg_index == args.size()) return fail();
                addition = args[arg_index].second.size();
                i = close + 1;
            }
        } else if (tmpl[i] == '}') {
            if (i + 1 < tmpl.size() && tmpl[i + 1] == '}') {
                i += 2;
            } else {
                return fail();
            }
        } else {
            ++i;
        }
        if (addition > std::numeric_limits<size_t>::max() - required) return fail();
        required += addition;
    }

    // Every supplied argument must appear at least once in the template.
    for (const auto& [name, value] : args) {
        (void)value;
        bool used = false;
        for (size_t i = 0; i < tmpl.size();) {
            if (tmpl[i] == '{' && i + 1 < tmpl.size() && tmpl[i + 1] == '{') {
                i += 2;
            } else if (tmpl[i] == '}' && i + 1 < tmpl.size() && tmpl[i + 1] == '}') {
                i += 2;
            } else if (tmpl[i] == '{') {
                const size_t close = tmpl.find('}', i + 1);
                if (close == std::string_view::npos) return fail();
                if (tmpl.substr(i + 1, close - i - 1) == name) used = true;
                i = close + 1;
            } else {
                ++i;
            }
        }
        if (!used) return fail();
    }
    if (required >= out_cap) return fail();

    // Second pass writes only after validation proves that the complete result fits.
    size_t written = 0;
    for (size_t i = 0; i < tmpl.size();) {
        if (tmpl[i] == '{' && i + 1 < tmpl.size() && tmpl[i + 1] == '{') {
            out_buf[written++] = '{';
            i += 2;
        } else if (tmpl[i] == '}' && i + 1 < tmpl.size() && tmpl[i + 1] == '}') {
            out_buf[written++] = '}';
            i += 2;
        } else if (tmpl[i] == '{') {
            const size_t close = tmpl.find('}', i + 1);
            const std::string_view name = tmpl.substr(i + 1, close - i - 1);
            const size_t arg_index = find_arg(name);
            const std::string_view value = args[arg_index].second;
            for (char c : value) out_buf[written++] = c;
            i = close + 1;
        } else {
            out_buf[written++] = tmpl[i++];
        }
    }
    out_buf[written] = '\0';
    return std::string_view(out_buf, written);
}

std::string formatI18nNamed(
    const LanguageState& state,
    StrId id,
    std::span<const std::pair<std::string_view, std::string_view>> args) {
    const std::string text = tr(state, id);
    size_t capacity = text.size() + 1;
    for (const auto& [name, value] : args) {
        std::string token;
        token.reserve(name.size() + 2);
        token.push_back('{');
        token.append(name);
        token.push_back('}');
        size_t position = 0;
        while ((position = text.find(token, position)) != std::string::npos) {
            if (value.size() > std::numeric_limits<size_t>::max() - capacity) return {};
            capacity += value.size();
            position += token.size();
        }
    }
    if (capacity > std::string{}.max_size()) return {};
    std::string output(capacity, '\0');
    const std::string_view formatted = formatI18nTemplate(text, args, output.data(), output.size());
    if (formatted.empty() && !text.empty()) return {};
    output.resize(formatted.size());
    return output;
}

}  // namespace rtx
