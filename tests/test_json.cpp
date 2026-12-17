// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// Tests for the central JSON boundary (rtx/json.h).

#include "rtx/json.h"

#include <cstddef>
#include <string>
#include <string_view>

#include "test_framework.h"

namespace {

using rtx::json::Json;

bool rejects(std::string_view text) {
    return !rtx::json::parseJson(text).has_value();
}

std::string nestedArrays(std::size_t depth) {
    std::string text(depth, '[');
    text += '0';
    text.append(depth, ']');
    return text;
}

std::string nestedObjects(std::size_t depth) {
    std::string text;
    for (std::size_t i = 0; i < depth; ++i) {
        text += "{\"a\":";
    }
    text += '0';
    text.append(depth, '}');
    return text;
}

}  // namespace

RTX_TEST(json_parses_top_level_values) {
    const auto object = rtx::json::parseJson(R"({"a":1})");
    RTX_REQUIRE(object.has_value());
    RTX_CHECK(object->is_object());
    RTX_CHECK_EQ((*object)["a"].get<int>(), 1);

    const auto array = rtx::json::parseJson("[1,2,3]");
    RTX_REQUIRE(array.has_value());
    RTX_CHECK(array->is_array());
    RTX_CHECK_EQ(array->size(), std::size_t{3});

    const auto number = rtx::json::parseJson("42");
    RTX_REQUIRE(number.has_value());
    RTX_CHECK(number->is_number_integer());

    const auto text = rtx::json::parseJson("\"text\"");
    RTX_REQUIRE(text.has_value());
    RTX_CHECK_EQ(text->get<std::string>(), std::string("text"));

    const auto boolean = rtx::json::parseJson("true");
    RTX_REQUIRE(boolean.has_value());
    RTX_CHECK(boolean->get<bool>());

    const auto null_value = rtx::json::parseJson("null");
    RTX_REQUIRE(null_value.has_value());
    RTX_CHECK(null_value->is_null());
}

RTX_TEST(json_rejects_duplicate_keys) {
    RTX_CHECK(rejects(R"({"a":1,"a":2})"));
    RTX_CHECK(rejects(R"({"outer":{"a":1,"a":2}})"));
    RTX_CHECK(rejects(R"({"outer":{"a":1},"outer":{"b":2}})"));

    // The same key in sibling objects is not a duplicate.
    const auto siblings = rtx::json::parseJson(R"({"x":{"k":1},"y":{"k":2}})");
    RTX_REQUIRE(siblings.has_value());
    RTX_CHECK_EQ((*siblings)["x"]["k"].get<int>(), 1);
    RTX_CHECK_EQ((*siblings)["y"]["k"].get<int>(), 2);
}

RTX_TEST(json_accepts_unicode_and_surrogate_pairs) {
    const auto parsed = rtx::json::parseJson(R"({"text":"caf\u00e9 \uD83D\uDE00"})");
    RTX_REQUIRE(parsed.has_value());
    RTX_CHECK_EQ((*parsed)["text"].get<std::string>(),
                 std::string("caf\xC3\xA9 \xF0\x9F\x98\x80"));

    const auto serialized = rtx::json::dumpJson(*parsed);
    RTX_REQUIRE(serialized.has_value());
    const auto reparsed = rtx::json::parseJson(*serialized);
    RTX_REQUIRE(reparsed.has_value());
    RTX_CHECK(*reparsed == *parsed);
}

RTX_TEST(json_rejects_invalid_utf8) {
    std::string text = R"({"s":")";
    text.push_back(static_cast<char>(0xFF));
    text += "\"}";
    RTX_CHECK(rejects(text));

    // The strict serializer reports invalid UTF-8 instead of replacing it.
    Json value = Json::object();
    value["s"] = std::string(1, static_cast<char>(0xFF));
    RTX_CHECK(!rtx::json::dumpJson(value).has_value());
}

RTX_TEST(json_enforces_nesting_depth) {
    RTX_REQUIRE(rtx::json::parseJson(nestedArrays(rtx::json::kMaxNestingDepth)).has_value());
    RTX_CHECK(rejects(nestedArrays(rtx::json::kMaxNestingDepth + 1)));
    RTX_REQUIRE(rtx::json::parseJson(nestedObjects(rtx::json::kMaxNestingDepth)).has_value());
    RTX_CHECK(rejects(nestedObjects(rtx::json::kMaxNestingDepth + 1)));
}

RTX_TEST(json_rejects_numeric_overflow) {
    RTX_CHECK(rejects("18446744073709551616"));   // 2^64
    RTX_CHECK(rejects("-9223372036854775809"));   // below int64 minimum
    RTX_CHECK(rejects("1e309"));                  // non-finite double
    RTX_CHECK(rejects("-1e400"));

    const auto uint64_max = rtx::json::parseJson("18446744073709551615");
    RTX_REQUIRE(uint64_max.has_value());
    RTX_CHECK(uint64_max->is_number_unsigned());

    const auto int64_min = rtx::json::parseJson("-9223372036854775808");
    RTX_REQUIRE(int64_min.has_value());
    RTX_CHECK(int64_min->is_number_integer());
}

RTX_TEST(json_rejects_comments) {
    RTX_CHECK(rejects("{\"a\":1} // trailing"));
    RTX_CHECK(rejects("/* leading */ {\"a\":1}"));
    RTX_CHECK(rejects("{\"a\": /* inline */ 1}"));
}

RTX_TEST(json_rejects_trailing_commas) {
    RTX_CHECK(rejects(R"({"a":1,})"));
    RTX_CHECK(rejects("[1,2,]"));
}

RTX_TEST(json_rejects_truncated_documents) {
    RTX_CHECK(rejects(R"({"a":)"));
    RTX_CHECK(rejects("[1,2"));
    RTX_CHECK(rejects("\"unterminated"));
    RTX_CHECK(rejects(R"({"a":1} trailing)"));
}

RTX_TEST(json_rejects_empty_documents) {
    RTX_CHECK(rejects(""));
    RTX_CHECK(rejects(" \t\r\n "));
}

RTX_TEST(json_errors_are_invalid_argument) {
    const auto result = rtx::json::parseJson("{");
    RTX_REQUIRE(!result.has_value());
    RTX_CHECK_EQ(result.error().code, rtx::ErrorCode::InvalidArgument);
}
