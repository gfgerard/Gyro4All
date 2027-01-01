// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// Whether gyrolib.ini says what GyroLib already has. GyroLib saves the file itself on every change in its panel, and
// loading it back isn't harmless: gl_load_settings drops the bias automatic calibration learned (only a manual one is in
// the file), so the view drifts until the controller lies still again.
#include <gyrolib/gyrolib.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <system_error>

namespace gyro4all {

inline std::optional<std::string> file_text(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    std::string text{std::istreambuf_iterator<char>(in), {}};
    if (in.bad()) return {};
    return text;
}

// GyroLib writes its settings to a file beside gyrolib.ini, to compare the two. On GyroLib's owner thread, like every other
// call. False when it can't tell: the file is then loaded, as an edit by hand is.
inline bool gyrolib_file_is_current(gl_context* ctx, const std::string& ini) {
    const auto to_path = [](const std::string& utf8) {
        return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
    };
    const std::string copy = ini + ".check";
    const auto copy_path = to_path(copy);
    std::error_code ignored;
    std::filesystem::remove(copy_path, ignored);
    const bool saved = gl_save_settings(ctx, copy.c_str()) == GL_OK;
    gl_set_settings_path(ctx, ini.c_str());  // a save also moves GyroLib's own saves to its path
    const auto held = saved ? file_text(copy_path) : std::nullopt;
    std::filesystem::remove(copy_path, ignored);
    return held && held == file_text(to_path(ini));
}

}  // namespace gyro4all
