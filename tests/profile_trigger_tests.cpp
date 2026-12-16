// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#include "profile_trigger.hpp"

#include <cstdio>

void run_profile_trigger_tests(int& checks, int& failed) {
    using gyro4all::parse_profile_trigger_threshold;
    constexpr struct {
        const char* setting;
        int expected;
    } cases[] = {
        {"", 8001},        // Legacy: 8000 is released and 8001 is pressed.
        {"24.4", 8001},    // Explicit default matches an existing INI without the key.
        {"1", 328},
        {"50", 16384},
        {"75.5", 24740},
        {"100", 32767},    // Only the maximum SDL axis value counts as a full pull.
        {"0", 8001},
        {"0.99", 8001},
        {"100.01", 8001},
        {"garbage", 8001},
        {"50%", 8001},
        {"nan", 8001},
        {"inf", 8001},
    };

    for (const auto& test : cases) {
        ++checks;
        const int actual = parse_profile_trigger_threshold(test.setting);
        if (actual != test.expected) {
            ++failed;
            std::printf("  FAILED profile trigger threshold '%s': expected %d, got %d\n",
                        test.setting, test.expected, actual);
        }
    }
}
