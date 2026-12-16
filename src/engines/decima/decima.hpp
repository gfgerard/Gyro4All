// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once

#include <algorithm>
#include <cwctype>
#include <string_view>

// The Decima engine module (engines/decima/), for src/engine_registry.cpp.
namespace gyro4all {
class Engine;
namespace decima {
inline bool is_hzd_remastered_executable(std::wstring_view path) {
    const auto slash = path.find_last_of(L"\\/");
    const auto name = slash == std::wstring_view::npos ? path : path.substr(slash + 1);
    constexpr std::wstring_view expected = L"horizonzerodawnremastered.exe";
    return std::equal(name.begin(), name.end(), expected.begin(), expected.end(),
                      [](wchar_t actual, wchar_t wanted) { return std::towlower(actual) == std::towlower(wanted); });
}

Engine& engine();
}  // namespace decima
}  // namespace gyro4all
