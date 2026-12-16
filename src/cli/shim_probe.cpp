// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "shim_probe.h"

#include <algorithm>
#include <format>
#include <cstring>
#include <initializer_list>

#include "rtx/i18n.h"
#include "rtx/ngx_remaster.h"
#include "rtx/nvidia_shim.h"

namespace rtx::cli {
namespace {

std::string safeString(const char* value, size_t capacity) {
    if (value == nullptr) {
        return {};
    }
    size_t length = 0;
    while (length < capacity && value[length] != '\0') {
        ++length;
    }
    return std::string(value, length);
}
void appendUnicodeEscape(std::string& output, uint32_t codepoint) {
    if (codepoint <= 0xFFFFu) {
        output += std::format("\\u{:04x}", static_cast<unsigned int>(codepoint));
        return;
    }
    const uint32_t value = codepoint - 0x10000u;
    output += std::format("\\u{:04x}\\u{:04x}",
                          static_cast<unsigned int>(0xD800u + (value >> 10)),
                          static_cast<unsigned int>(0xDC00u + (value & 0x3FFu)));
}
bool decodeUtf8(const std::string& value, size_t offset, uint32_t* codepoint, size_t* length) {
    const auto byte = [&value](size_t index) {
        return static_cast<unsigned char>(value[index]);
    };
    const unsigned char lead = byte(offset);
    if (lead < 0x80) {
        *codepoint = lead;
        *length = 1;
        return true;
    }
    if (lead >= 0xC2 && lead <= 0xDF) {
        if (offset + 1 >= value.size()) {
            return false;
        }
        const unsigned char second = byte(offset + 1);
        if ((second & 0xC0) != 0x80) {
            return false;
        }
        *codepoint = ((lead & 0x1Fu) << 6) | (second & 0x3Fu);
        *length = 2;
        return true;
    }
    if (lead >= 0xE0 && lead <= 0xEF) {
        if (offset + 2 >= value.size()) {
            return false;
        }
        const unsigned char second = byte(offset + 1);
        const unsigned char third = byte(offset + 2);
        if ((second & 0xC0) != 0x80 || (third & 0xC0) != 0x80) {
            return false;
        }
        if ((lead == 0xE0 && second < 0xA0) || (lead == 0xED && second >= 0xA0)) {
            return false;
        }
        *codepoint = ((lead & 0x0Fu) << 12) | ((second & 0x3Fu) << 6) | (third & 0x3Fu);
        *length = 3;
        return true;
    }
    if (lead >= 0xF0 && lead <= 0xF4) {
        if (offset + 3 >= value.size()) {
            return false;
        }
        const unsigned char second = byte(offset + 1);
        const unsigned char third = byte(offset + 2);
        const unsigned char fourth = byte(offset + 3);
        if ((second & 0xC0) != 0x80 || (third & 0xC0) != 0x80 ||
            (fourth & 0xC0) != 0x80) {
            return false;
        }
        if ((lead == 0xF0 && second < 0x90) || (lead == 0xF4 && second >= 0x90)) {
            return false;
        }
        *codepoint = ((lead & 0x07u) << 18) | ((second & 0x3Fu) << 12) |
                     ((third & 0x3Fu) << 6) | (fourth & 0x3Fu);
        *length = 4;
        return true;
    }
    return false;
}
}  // namespace

std::string escapeJson(const std::string& value) {
    std::string output;
    output.reserve(value.size());
// Emit pure ASCII.  \uXXXX escapes survive shells and log collectors that
// decode a child process's UTF-8 stdout with a legacy code page before saving
// it.  Invalid UTF-8 is replaced with U+FFFD so the JSON is always well formed.
    for (size_t index = 0; index < value.size();) {
        const unsigned char c = static_cast<unsigned char>(value[index]);
        switch (c) {
            case '"':
                output += "\\\"";
                ++index;
                break;
            case '\\':
                output += "\\\\";
                ++index;
                break;
            case '\n':
                output += "\\n";
                ++index;
                break;
            case '\r':
                output += "\\r";
                ++index;
                break;
            case '\t':
                output += "\\t";
                ++index;
                break;
            default:
                if (c < 0x20) {
                    appendUnicodeEscape(output, c);
                    ++index;
                } else if (c < 0x80) {
                    output += static_cast<char>(c);
                    ++index;
                } else {
                    uint32_t codepoint = 0;
                    size_t length = 0;
                    if (decodeUtf8(value, index, &codepoint, &length)) {
                        appendUnicodeEscape(output, codepoint);
                        index += length;
                    } else {
                        output += "\\ufffd";
                        ++index;
                    }
                }
                break;
        }
    }
    return output;
}
namespace {
std::string localizedMessage(
    rtx::StrId id,
    std::initializer_list<std::pair<std::string_view, std::string_view>> args) {
    return rtx::formatI18nNamed(id,
        std::span<const std::pair<std::string_view, std::string_view>>(args.begin(), args.size()));
}

const char* resultLabel(int32_t result) { return rtxResultName(static_cast<RtxResult>(result)); }
}  // namespace

std::string capabilityList(uint32_t caps) {
    const struct {
        uint32_t bit;
        const char* name;
    } names[] = {
        {RTX_CAP_NVDEC, "nvdec"},
        {RTX_CAP_NVENC_HEVC10, "nvenc-hevc10"},
        {RTX_CAP_NVENC_AV1, "nvenc-av1"},
        {RTX_CAP_VSR, "vsr"},
        {RTX_CAP_TRUEHDR, "truehdr"},
        {RTX_CAP_NVOFA, "nvofa"},
        {RTX_CAP_RESERVED_6, "reserved-6"},
        {RTX_CAP_D3D12_INTEROP, "d3d12-interop"},
        {RTX_CAP_CPU_REFERENCE, "cpu-reference"},
    };
    std::string out;
    for (const auto& entry : names) {
        if ((caps & entry.bit) == 0) continue;
        if (!out.empty()) out += ", ";
        out += entry.name;
    }
    return out.empty() ? "none" : out;
}
ShimProbeResult probeShim() {
    rtx::NvidiaShim shim;
    std::string error;
    RtxDiagnostics diagnostics{};
    if (!shim.open(&error)) {
        return {false, {}, error, 0u, RTX_ERR_DLL_MISSING, diagnostics};
    }
    const int32_t res = static_cast<int32_t>(shim.probe(&diagnostics));
    return {true, shim.path(), {}, RTX_SHIM_ABI_VERSION, res, diagnostics};
}
std::string formatProbeHuman(const ShimProbeResult& probe) {
    const auto& [loaded, path, error, abi_version, result, diagnostics] = probe;
    std::string out = rtx::tr(rtx::StrId::CliShimProbeTitle) + "\n";
    if (!loaded) {
        const std::string unavailable = rtx::tr(rtx::StrId::CliUnavailable);
        out += "  " + localizedMessage(rtx::StrId::CliStatusLabel, {{"status", unavailable}}) + "\n";
        out += "  " + localizedMessage(rtx::StrId::CliDetailLine, {{"detail", error}}) + "\n";
        return out;
    }
    const std::string version = std::to_string(abi_version);
    const std::string result_code = std::to_string(result);
    out += "  " + localizedMessage(rtx::StrId::CliShimLine,
                                  {{"path", path}, {"version", version}}) + "\n";
    out += "  " + localizedMessage(rtx::StrId::CliResultLine,
                                  {{"result", result_code}, {"label", resultLabel(result)}}) + "\n";
    if (!error.empty()) {
        out += "  " + localizedMessage(rtx::StrId::CliDiagnosticLine, {{"detail", error}}) + "\n";
    }
    const std::string summary = safeString(diagnostics.summary, sizeof(diagnostics.summary));
    out += "  " + localizedMessage(rtx::StrId::CliSummaryLine, {{"summary", summary}}) + "\n";
    if (diagnostics.device.name[0] != '\0') {
        const std::string device = safeString(diagnostics.device.name, sizeof(diagnostics.device.name));
        const std::string major = std::to_string(diagnostics.device.compute_major);
        const std::string minor = std::to_string(diagnostics.device.compute_minor);
        const std::string vram = std::to_string(diagnostics.device.vram_bytes / (1024ull * 1024ull));
        const std::string cuda_version = std::to_string(diagnostics.device.cuda_version);
        const std::string capabilities = diagnostics.device.capabilities == 0
            ? rtx::tr(rtx::StrId::CliNoCapabilities)
            : capabilityList(diagnostics.device.capabilities);
        out += "  " + localizedMessage(rtx::StrId::CliDeviceLine, {{"device", device}}) + "\n";
        out += "  " + localizedMessage(rtx::StrId::CliComputeLine,
                                       {{"major", major}, {"minor", minor}}) + "\n";
        out += "  " + localizedMessage(rtx::StrId::CliVramLine, {{"mib", vram}}) + "\n";
        out += "  " + localizedMessage(rtx::StrId::CliCudaLine, {{"version", cuda_version}}) + "\n";
        out += "  " + localizedMessage(rtx::StrId::CliCapabilitiesLine,
                                       {{"capabilities", capabilities}}) + "\n";
    }
    out += "  " + rtx::tr(rtx::StrId::CliComponentsTitle) + "\n";
    const uint32_t component_count = std::min<uint32_t>(diagnostics.component_count, RTX_MAX_COMPONENTS);
    for (uint32_t i = 0; i < component_count; ++i) {
        const RtxComponentInfo& c = diagnostics.components[i];
        const std::string present = c.present ? "x" : " ";
        const std::string name = safeString(c.name, sizeof(c.name));
        const std::string version_text = c.version != 0 ? std::format(" v{}", c.version) : "";
        const std::string raw_note = safeString(c.note, sizeof(c.note));
        const std::string note = raw_note.empty() ? "" : " - " + raw_note;
        out += "    " + localizedMessage(rtx::StrId::CliComponentLine, {
            {"present", present}, {"name", name}, {"version", version_text}, {"note", note},
        }) + "\n";
    }
    return out;
}
std::string formatProbeJson(const ShimProbeResult& probe) {
    const auto& [loaded, path, error, abi_version, result, diagnostics] = probe;
    std::string out = std::format(
        "{{\n"
        "  \"loaded\": {},\n"
        "  \"path\": \"{}\",\n"
        "  \"error\": \"{}\",\n"
        "  \"abi_version\": {},\n"
        "  \"result\": {},\n"
        "  \"result_name\": \"{}\",\n"
        "  \"diagnostics\": {{\n"
        "    \"summary\": \"{}\",\n"
        "    \"device\": {{\n"
        "      \"name\": \"{}\",\n"
        "      \"compute_major\": {},\n"
        "      \"compute_minor\": {},\n"
        "      \"vram_bytes\": {},\n"
        "      \"cuda_version\": {},\n"
        "      \"capabilities\": {},\n"
        "      \"capability_names\": \"{}\"\n"
        "    }},\n"
        "    \"components\": [\n",
        loaded ? "true" : "false", escapeJson(path), escapeJson(error),
        abi_version, result, resultLabel(result),
        escapeJson(safeString(diagnostics.summary, sizeof(diagnostics.summary))),
        escapeJson(safeString(diagnostics.device.name, sizeof(diagnostics.device.name))),
        diagnostics.device.compute_major, diagnostics.device.compute_minor,
        diagnostics.device.vram_bytes, diagnostics.device.cuda_version,
        diagnostics.device.capabilities,
        escapeJson(capabilityList(diagnostics.device.capabilities)));
    const uint32_t component_count = std::min<uint32_t>(diagnostics.component_count, RTX_MAX_COMPONENTS);
    for (uint32_t i = 0; i < component_count; ++i) {
        const RtxComponentInfo& c = diagnostics.components[i];
        out += std::format(
            "      {{\"name\": \"{}\", \"present\": {}, \"version\": {}, \"path\": \"{}\", \"note\": \"{}\"{}\n",
            escapeJson(safeString(c.name, sizeof(c.name))),
            c.present ? "true" : "false", c.version,
            escapeJson(safeString(c.path, sizeof(c.path))),
            escapeJson(safeString(c.note, sizeof(c.note))),
            i + 1 < component_count ? "}," : "}");
    }
    out += "    ]\n  }\n}\n";
    return out;
}

std::string formatCombinedProbeJson(const ShimProbeResult& probe) {
    std::string base = formatProbeJson(probe);
    rtx::NgxRemasterBridge bridge;
    std::string error;
    const bool opened = bridge.open(&error);
    RtxNgxBridgeCaps caps{};
    const RtxResult result = opened ? bridge.queryCaps(&caps) : RTX_ERR_DLL_MISSING;

    const std::string needle = "}\n";
    const auto pos = base.rfind(needle);
    if (pos != std::string::npos) {
        const std::string ngx = std::format(
            ",\n  \"ngx_bridge\": {{\n"
            "    \"available\": {},\n"
            "    \"bridge\": \"{}\",\n"
            "    \"vsr\": {},\n"
            "    \"truehdr\": {},\n"
            "    \"d3d12\": {},\n"
            "    \"cuda_interop\": {},\n"
            "    \"result\": {}\n"
            "  }}\n}}\n",
            opened ? "true" : "false",
            escapeJson(opened ? bridge.path() : ""),
            caps.vsr_available != 0 ? "true" : "false",
            caps.truehdr_available != 0 ? "true" : "false",
            caps.d3d12_device_created != 0 ? "true" : "false",
            caps.cuda_interop_available != 0 ? "true" : "false",
            static_cast<int>(result));
        base.replace(pos, needle.length(), ngx);
    }
    return base;
}
}  // namespace rtx::cli
