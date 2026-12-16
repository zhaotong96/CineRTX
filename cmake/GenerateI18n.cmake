# SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
# Copyright (C) 2026 RTX Transcode Engine contributors

cmake_minimum_required(VERSION 3.25)

# I18N_LOCALE_FILES is the ordered list of locales/*.json files.  The order is
# the Language enum order: rows of the generated table are indexed by
# static_cast<size_t>(Language), so the list must match include/rtx/i18n.h.
foreach(_required I18N_LOCALE_FILES I18N_STRID_HEADER)
    if(NOT DEFINED ${_required} OR "${${_required}}" STREQUAL "")
        message(FATAL_ERROR "[CineRTX i18n] missing required argument ${_required}")
    endif()
endforeach()
if(NOT I18N_VALIDATE_ONLY AND (NOT DEFINED I18N_OUTPUT_FILE OR "${I18N_OUTPUT_FILE}" STREQUAL ""))
    message(FATAL_ERROR "[CineRTX i18n] missing required argument I18N_OUTPUT_FILE")
endif()

include("${CMAKE_CURRENT_LIST_DIR}/ValidateLocales.cmake")
rtx_validate_locales("${I18N_LOCALE_FILES}" "${I18N_STRID_HEADER}" _RTX_I18N_IDS)

list(LENGTH _RTX_I18N_IDS _RTX_I18N_IDS_LENGTH)
list(LENGTH I18N_LOCALE_FILES _RTX_I18N_LOCALE_COUNT)
if(I18N_VALIDATE_ONLY)
    message(STATUS "[CineRTX i18n] validated ${_RTX_I18N_IDS_LENGTH} locale entries across ${_RTX_I18N_LOCALE_COUNT} locale(s)")
    return()
endif()

function(_rtx_escape_cpp_wide_literal out_var value)
    string(REPLACE "\\" "\\\\" _escaped "${value}")
    string(REPLACE "\"" "\\\"" _escaped "${_escaped}")
    string(REPLACE "\r" "\\r" _escaped "${_escaped}")
    string(REPLACE "\n" "\\n" _escaped "${_escaped}")
    string(REPLACE "\t" "\\t" _escaped "${_escaped}")
    set(${out_var} "L\"${_escaped}\"" PARENT_SCOPE)
endfunction()

get_filename_component(_output_dir "${I18N_OUTPUT_FILE}" DIRECTORY)
file(MAKE_DIRECTORY "${_output_dir}")
file(WRITE "${I18N_OUTPUT_FILE}"
    "// Generated from locales/*.json. Do not edit.\n"
    "#include \"rtx/detail/i18n_catalog.h\"\n\n"
    "namespace rtx::detail {\n\n"
    "const wchar_t* const kTableW[static_cast<size_t>(Language::Count)][kStrIdCount] = {\n")

foreach(_locale_file IN LISTS I18N_LOCALE_FILES)
    get_filename_component(_locale_tag "${_locale_file}" NAME_WE)
    file(READ "${_locale_file}" _locale_json)
    file(APPEND "${I18N_OUTPUT_FILE}" "    { // ${_locale_tag}\n")
    foreach(_id IN LISTS _RTX_I18N_IDS)
        string(JSON _text GET "${_locale_json}" messages "${_id}" text)
        _rtx_escape_cpp_wide_literal(_literal "${_text}")
        file(APPEND "${I18N_OUTPUT_FILE}" "        ${_literal}, // ${_id}\n")
    endforeach()
    file(APPEND "${I18N_OUTPUT_FILE}" "    },\n")
endforeach()

file(APPEND "${I18N_OUTPUT_FILE}" "};\n\nconst char* const kLocaleTags[] = {\n")
foreach(_locale_file IN LISTS I18N_LOCALE_FILES)
    get_filename_component(_locale_tag "${_locale_file}" NAME_WE)
    file(APPEND "${I18N_OUTPUT_FILE}" "    \"${_locale_tag}\",\n")
endforeach()

file(APPEND "${I18N_OUTPUT_FILE}" "};\n\nconst char* const kLanguageTokens[] = {\n")
foreach(_locale_file IN LISTS I18N_LOCALE_FILES)
    get_filename_component(_locale_tag "${_locale_file}" NAME_WE)
    string(REGEX REPLACE "-.*$" "" _language_token "${_locale_tag}")
    file(APPEND "${I18N_OUTPUT_FILE}" "    \"${_language_token}\",\n")
endforeach()

file(APPEND "${I18N_OUTPUT_FILE}" "};\n\nconst char* const kStrIdNames[kStrIdCount] = {\n")
foreach(_id IN LISTS _RTX_I18N_IDS)
    file(APPEND "${I18N_OUTPUT_FILE}" "    \"${_id}\",\n")
endforeach()
file(APPEND "${I18N_OUTPUT_FILE}" "};\n\n}  // namespace rtx::detail\n")
message(STATUS "[CineRTX i18n] validated ${_RTX_I18N_IDS_LENGTH} locale entries across ${_RTX_I18N_LOCALE_COUNT} locale(s)")
