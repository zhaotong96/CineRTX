# SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
# Copyright (C) 2026 RTX Transcode Engine contributors
#
# CycloneDX 1.5 JSON SBOM for a staged portable package.
#
# Usage:
#   cmake -DSTAGE_DIR=<staged package> -DOUTPUT_FILE=<out.cdx.json>
#         -DPRODUCT_NAME=CineRTX -DVERSION=<version> -DPLATFORM=<platform>
#         -DCOMPONENTS="<name>|<version>|<license>|<url>|<description>;..."
#         -P cmake/GenerateSbom.cmake
#
# Every staged file becomes a "file" component with its SHA-256.  The
# COMPONENTS entries become "library" components (empty fields are omitted).
# The document is deterministic: files are sorted, and no timestamp or
# random serial number is written, so the same inputs produce the same SBOM.

foreach(_required STAGE_DIR OUTPUT_FILE PRODUCT_NAME VERSION PLATFORM)
    if(NOT DEFINED ${_required} OR "${${_required}}" STREQUAL "")
        message(FATAL_ERROR "[GenerateSbom] missing required argument ${_required}")
    endif()
endforeach()
if(NOT EXISTS "${STAGE_DIR}")
    message(FATAL_ERROR "[GenerateSbom] STAGE_DIR does not exist: ${STAGE_DIR}")
endif()

function(_sbom_escape out_var value)
    string(REPLACE "\\" "\\\\" _v "${value}")
    string(REPLACE "\"" "\\\"" _v "${_v}")
    string(REPLACE "\r" "\\r" _v "${_v}")
    string(REPLACE "\n" "\\n" _v "${_v}")
    string(REPLACE "\t" "\\t" _v "${_v}")
    set(${out_var} "${_v}" PARENT_SCOPE)
endfunction()

_sbom_escape(_product "${PRODUCT_NAME}")
_sbom_escape(_version "${VERSION}")
_sbom_escape(_platform "${PLATFORM}")

# --- components -----------------------------------------------------------
set(_component_entries "")
foreach(_spec IN LISTS COMPONENTS)
    if("${_spec}" STREQUAL "")
        continue()
    endif()
    string(REPLACE "|" ";" _fields "${_spec}")
    list(GET _fields 0 _c_name)
    list(GET _fields 1 _c_version)
    list(GET _fields 2 _c_license)
    list(GET _fields 3 _c_url)
    list(LENGTH _fields _field_count)
    if(_field_count GREATER 4)
        list(GET _fields 4 _c_description)
    else()
        set(_c_description "")
    endif()

    _sbom_escape(_c_name "${_c_name}")
    _sbom_escape(_c_version "${_c_version}")
    _sbom_escape(_c_license "${_c_license}")
    _sbom_escape(_c_url "${_c_url}")
    _sbom_escape(_c_description "${_c_description}")

    set(_entry "    {\n      \"type\": \"library\",\n      \"name\": \"${_c_name}\"")
    if(NOT _c_version STREQUAL "")
        string(APPEND _entry ",\n      \"version\": \"${_c_version}\"")
    endif()
    if(NOT _c_description STREQUAL "")
        string(APPEND _entry ",\n      \"description\": \"${_c_description}\"")
    endif()
    if(NOT _c_license STREQUAL "")
        string(APPEND _entry ",\n      \"licenses\": [{\"license\": {\"name\": \"${_c_license}\"}}]")
    endif()
    if(NOT _c_url STREQUAL "")
        string(APPEND _entry ",\n      \"externalReferences\": [{\"type\": \"website\", \"url\": \"${_c_url}\"}]")
    endif()
    string(APPEND _entry "\n    }")
    list(APPEND _component_entries "${_entry}")
endforeach()

# --- files ----------------------------------------------------------------
file(GLOB_RECURSE _staged_files "${STAGE_DIR}/*")
set(_package_files "")
foreach(_file IN LISTS _staged_files)
    if(IS_DIRECTORY "${_file}")
        continue()
    endif()
    file(RELATIVE_PATH _rel "${STAGE_DIR}" "${_file}")
    string(REPLACE "\\" "/" _rel "${_rel}")
    list(APPEND _package_files "${_rel}")
endforeach()
list(SORT _package_files)

set(_file_entries "")
foreach(_rel IN LISTS _package_files)
    file(SHA256 "${STAGE_DIR}/${_rel}" _sha)
    _sbom_escape(_rel "${_rel}")
    list(APPEND _file_entries
        "    {\n      \"type\": \"file\",\n      \"name\": \"${_rel}\",\n      \"hashes\": [{\"alg\": \"SHA-256\", \"content\": \"${_sha}\"}]\n    }")
endforeach()

set(_all_entries ${_component_entries} ${_file_entries})
list(LENGTH _all_entries _entry_count)
set(_entries_text "")
set(_index 0)
while(_index LESS _entry_count)
    list(GET _all_entries ${_index} _entry)
    if(_index GREATER 0)
        string(APPEND _entries_text ",\n")
    endif()
    string(APPEND _entries_text "${_entry}")
    math(EXPR _index "${_index} + 1")
endwhile()

set(_json "{
  \"bomFormat\": \"CycloneDX\",
  \"specVersion\": \"1.5\",
  \"version\": 1,
  \"metadata\": {
    \"component\": {
      \"type\": \"application\",
      \"name\": \"${_product}\",
      \"version\": \"${_version}\",
      \"properties\": [{\"name\": \"platform\", \"value\": \"${_platform}\"}]
    }
  },
  \"components\": [
${_entries_text}
  ]
}
")

get_filename_component(_out_dir "${OUTPUT_FILE}" DIRECTORY)
if(_out_dir)
    file(MAKE_DIRECTORY "${_out_dir}")
endif()
file(WRITE "${OUTPUT_FILE}" "${_json}")
message(STATUS "[GenerateSbom] wrote ${OUTPUT_FILE} (${_entry_count} components)")
