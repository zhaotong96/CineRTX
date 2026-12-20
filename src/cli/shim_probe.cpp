// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "shim_probe.h"

#include <algorithm>
#include <format>
#include <cstring>
#include <initializer_list>

#include "rtx/i18n.h"
#include "rtx/json.h"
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
// Fixed-size DLL buffers can hold arbitrary bytes.  The central boundary
// serializer is strict about UTF-8, so malformed sequences are first replaced
// with U+FFFD (nlohmann's replace handler) and re-read through the boundary;
// the resulting string is always representable.  The documents themselves are
// serialized by rtx::json::dumpJson below.
std::string validUtf8(std::string_view text) {
    const std::string quoted =
        rtx::json::Json(text).dump(-1, ' ', false, rtx::json::Json::error_handler_t::replace);
    auto parsed = rtx::json::parseJson(quoted);
    return parsed.has_value() ? parsed->get<std::string>() : std::string(text);
}
}  // namespace

std::string escapeJson(const std::string& value) {
    // Bare escaped text (without the surrounding quotes) for the CLI's
    // hand-formatted JSONL log/report lines in main.cpp.
    const auto dumped = rtx::json::dumpJson(rtx::json::Json(validUtf8(value)));
    if (!dumped.has_value()) return {};
    return dumped->substr(1, dumped->size() - 2);
}

std::string localizedMessage(
    const LanguageState& language, StrId id,
    std::initializer_list<std::pair<std::string_view, std::string_view>> args) {
    return formatI18nNamed(language, id,
                           std::span<const std::pair<std::string_view, std::string_view>>(
                               args.begin(), args.size()));
}

namespace {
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
std::string formatProbeHuman(const LanguageState& language, const ShimProbeResult& probe) {
    const auto& [loaded, path, error, abi_version, result, diagnostics] = probe;
    std::string out = rtx::tr(language, rtx::StrId::CliShimProbeTitle) + "\n";
    if (!loaded) {
        const std::string unavailable = rtx::tr(language, rtx::StrId::CliUnavailable);
        out += "  " + localizedMessage(language, rtx::StrId::CliStatusLabel, {{"status", unavailable}}) + "\n";
        out += "  " + localizedMessage(language, rtx::StrId::CliDetailLine, {{"detail", error}}) + "\n";
        return out;
    }
    const std::string version = std::to_string(abi_version);
    const std::string result_code = std::to_string(result);
    out += "  " + localizedMessage(language, rtx::StrId::CliShimLine,
                                  {{"path", path}, {"version", version}}) + "\n";
    out += "  " + localizedMessage(language, rtx::StrId::CliResultLine,
                                  {{"result", result_code}, {"label", resultLabel(result)}}) + "\n";
    if (!error.empty()) {
        out += "  " + localizedMessage(language, rtx::StrId::CliDiagnosticLine, {{"detail", error}}) + "\n";
    }
    const std::string summary = safeString(diagnostics.summary, sizeof(diagnostics.summary));
    out += "  " + localizedMessage(language, rtx::StrId::CliSummaryLine, {{"summary", summary}}) + "\n";
    if (diagnostics.device.name[0] != '\0') {
        const std::string device = safeString(diagnostics.device.name, sizeof(diagnostics.device.name));
        const std::string major = std::to_string(diagnostics.device.compute_major);
        const std::string minor = std::to_string(diagnostics.device.compute_minor);
        const std::string vram = std::to_string(diagnostics.device.vram_bytes / (1024ull * 1024ull));
        const std::string cuda_version = std::to_string(diagnostics.device.cuda_version);
        const std::string capabilities = diagnostics.device.capabilities == 0
            ? rtx::tr(language, rtx::StrId::CliNoCapabilities)
            : capabilityList(diagnostics.device.capabilities);
        out += "  " + localizedMessage(language, rtx::StrId::CliDeviceLine, {{"device", device}}) + "\n";
        out += "  " + localizedMessage(language, rtx::StrId::CliComputeLine,
                                       {{"major", major}, {"minor", minor}}) + "\n";
        out += "  " + localizedMessage(language, rtx::StrId::CliVramLine, {{"mib", vram}}) + "\n";
        out += "  " + localizedMessage(language, rtx::StrId::CliCudaLine, {{"version", cuda_version}}) + "\n";
        out += "  " + localizedMessage(language, rtx::StrId::CliCapabilitiesLine,
                                       {{"capabilities", capabilities}}) + "\n";
    }
    out += "  " + rtx::tr(language, rtx::StrId::CliComponentsTitle) + "\n";
    const uint32_t component_count = std::min<uint32_t>(diagnostics.component_count, RTX_MAX_COMPONENTS);
    for (uint32_t i = 0; i < component_count; ++i) {
        const RtxComponentInfo& c = diagnostics.components[i];
        const std::string present = c.present ? "x" : " ";
        const std::string name = safeString(c.name, sizeof(c.name));
        const std::string version_text = c.version != 0 ? std::format(" v{}", c.version) : "";
        const std::string raw_note = safeString(c.note, sizeof(c.note));
        const std::string note = raw_note.empty() ? "" : " - " + raw_note;
        out += "    " + localizedMessage(language, rtx::StrId::CliComponentLine, {
            {"present", present}, {"name", name}, {"version", version_text}, {"note", note},
        }) + "\n";
    }
    return out;
}
namespace {
rtx::json::Json probeDocument(const ShimProbeResult& probe) {
    const auto& [loaded, path, error, abi_version, result, diagnostics] = probe;
    rtx::json::Json doc = rtx::json::Json::object();
    doc["loaded"] = loaded;
    doc["path"] = validUtf8(path);
    doc["error"] = validUtf8(error);
    doc["abi_version"] = abi_version;
    doc["result"] = result;
    doc["result_name"] = resultLabel(result);

    rtx::json::Json device = rtx::json::Json::object();
    device["name"] = validUtf8(safeString(diagnostics.device.name, sizeof(diagnostics.device.name)));
    device["compute_major"] = diagnostics.device.compute_major;
    device["compute_minor"] = diagnostics.device.compute_minor;
    device["vram_bytes"] = diagnostics.device.vram_bytes;
    device["cuda_version"] = diagnostics.device.cuda_version;
    device["capabilities"] = diagnostics.device.capabilities;
    device["capability_names"] = capabilityList(diagnostics.device.capabilities);

    rtx::json::Json components = rtx::json::Json::array();
    const uint32_t component_count = std::min<uint32_t>(diagnostics.component_count, RTX_MAX_COMPONENTS);
    for (uint32_t i = 0; i < component_count; ++i) {
        const RtxComponentInfo& c = diagnostics.components[i];
        rtx::json::Json item = rtx::json::Json::object();
        item["name"] = validUtf8(safeString(c.name, sizeof(c.name)));
        item["present"] = c.present != 0;
        item["version"] = c.version;
        item["path"] = validUtf8(safeString(c.path, sizeof(c.path)));
        item["note"] = validUtf8(safeString(c.note, sizeof(c.note)));
        components.push_back(std::move(item));
    }

    rtx::json::Json diag = rtx::json::Json::object();
    diag["summary"] = validUtf8(safeString(diagnostics.summary, sizeof(diagnostics.summary)));
    diag["device"] = std::move(device);
    diag["components"] = std::move(components);
    doc["diagnostics"] = std::move(diag);
    return doc;
}
std::string dumpDocument(const rtx::json::Json& doc) {
    const auto dumped = rtx::json::dumpJson(doc);
    return dumped.has_value() ? *dumped + "\n" : std::string{};
}
}  // namespace

std::string formatProbeJson(const ShimProbeResult& probe) {
    return dumpDocument(probeDocument(probe));
}

std::string formatCombinedProbeJson(const ShimProbeResult& probe) {
    rtx::json::Json doc = probeDocument(probe);
    rtx::NgxRemasterBridge bridge;
    std::string error;
    const bool opened = bridge.open(&error);
    RtxNgxBridgeCaps caps{};
    const RtxResult result = opened ? bridge.queryCaps(&caps) : RTX_ERR_DLL_MISSING;

    rtx::json::Json ngx = rtx::json::Json::object();
    ngx["available"] = opened;
    ngx["bridge"] = opened ? validUtf8(bridge.path()) : std::string{};
    ngx["vsr"] = caps.vsr_available != 0;
    ngx["truehdr"] = caps.truehdr_available != 0;
    ngx["d3d12"] = caps.d3d12_device_created != 0;
    ngx["cuda_interop"] = caps.cuda_interop_available != 0;
    ngx["result"] = static_cast<int>(result);
    doc["ngx_bridge"] = std::move(ngx);
    return dumpDocument(doc);
}
}  // namespace rtx::cli
