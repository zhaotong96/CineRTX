// SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
// Copyright (C) 2026 RTX Transcode Engine contributors
//
// Single configuration point for magic_enum.
//
// Every translation unit must include this header instead of
// <magic_enum/magic_enum.hpp>: magic_enum relies on inline variables, so a
// different MAGIC_ENUM_RANGE_* configuration in any TU would be an ODR
// violation. The range is widened because StrId has more than 128 entries and
// the magic_enum default (-128..128) would silently miss them.

#ifndef RTX_ENUM_REFLECTION_H
#define RTX_ENUM_REFLECTION_H

#ifndef MAGIC_ENUM_RANGE_MIN
#define MAGIC_ENUM_RANGE_MIN -128
#endif
#ifndef MAGIC_ENUM_RANGE_MAX
#define MAGIC_ENUM_RANGE_MAX 512
#endif

#include <magic_enum/magic_enum.hpp>

#endif  // RTX_ENUM_REFLECTION_H
