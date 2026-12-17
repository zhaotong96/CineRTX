// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors

#include "rtx/status.h"

#include <iterator>
#include <string>
#include <utility>

#include "rtx/enum_reflection.h"

namespace rtx {
namespace {

// Stable diagnostic names of ErrorCode: one table drives errorCodeName, and
// magic_enum checks at compile time that it covers every enumerator.
constexpr std::pair<ErrorCode, const char*> kErrorCodeNames[] = {
    {ErrorCode::Ok, "OK"},
    {ErrorCode::InvalidArgument, "INVALID_ARGUMENT"},
    {ErrorCode::NotFound, "NOT_FOUND"},
    {ErrorCode::Io, "IO_ERROR"},
    {ErrorCode::Unsupported, "UNSUPPORTED"},
    {ErrorCode::DllMissing, "DLL_MISSING"},
    {ErrorCode::ArchUnsupported, "ARCH_UNSUPPORTED"},
    {ErrorCode::DriverTooOld, "DRIVER_TOO_OLD"},
    {ErrorCode::DeviceLost, "DEVICE_LOST"},
    {ErrorCode::OutOfMemory, "OUT_OF_MEMORY"},
    {ErrorCode::NgxFailure, "NGX_FAILURE"},
    {ErrorCode::Reserved11, "RESERVED_11"},
    {ErrorCode::Config, "CONFIG_ERROR"},
    {ErrorCode::State, "INVALID_STATE"},
    {ErrorCode::Timeout, "TIMEOUT"},
    {ErrorCode::Internal, "INTERNAL_ERROR"},
};
static_assert(magic_enum::enum_count<ErrorCode>() == std::size(kErrorCodeNames),
              "ErrorCode name table must cover every enumerator");
// Numeric values are a stable diagnostic ABI: never renumber, and 12 stays unused.
static_assert(static_cast<int>(ErrorCode::Ok) == 0 && static_cast<int>(ErrorCode::Reserved11) == 11 &&
                  static_cast<int>(ErrorCode::Config) == 13 && static_cast<int>(ErrorCode::Internal) == 16,
              "ErrorCode integer values are part of the diagnostic ABI");

}  // namespace

const char* errorCodeName(ErrorCode code) noexcept {
    for (const auto& [value, name] : kErrorCodeNames) {
        if (value == code) return name;
    }
    return "UNKNOWN";
}
std::string Error::toString() const {
    std::string result = errorCodeName(code);
    result += ": ";
    result += message;
    if (!detail.empty()) {
        result += " (";
        result += detail;
        result += ")";
    }
    return result;
}
}  // namespace rtx
