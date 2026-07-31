// Copyright (c) 2026 Rune Skovbo Johansen
// SPDX-License-Identifier: MPL-2.0
#include <layerprocgen/version.hpp>

namespace runevision::layerprocgen {
std::string_view version() noexcept { return LPCG_VERSION; }
}
