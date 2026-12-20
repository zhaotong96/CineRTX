# SPDX-License-Identifier: GPL-3.0-or-later WITH Plugin-Exception
# Copyright (C) 2026 RTX Transcode Engine contributors
#
# Toolchain entry kept for the zig-windows preset.  The preset name does NOT
# select Zig: compiler selection is centralized in cmake/RtxToolchain.cmake
# (explicit cache/RTX_ZIG > MSVC > Clang > GCC > provisioned GCC > Zig), which
# CMakeLists.txt also includes before project() for preset-less configures.
# This file stays thin so there is exactly one selection implementation.

include("${CMAKE_CURRENT_LIST_DIR}/RtxToolchain.cmake")
