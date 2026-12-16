// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#include "trigger_trace.hpp"

#include <cstdio>
#include <string>

// TriggerTrace (core/trigger_trace.hpp): one line per hold, the held trigger's range and 3% moves after 200 ms.
void run_trigger_trace_tests(int& checks, int& failed) {
    const auto check = [&](bool ok, const char* what, const std::string& line) {
        ++checks;
        if (!ok) {
            ++failed;
            std::printf("  FAILED trigger trace: %s ('%s')\n", what, line.c_str());
        }
    };
    constexpr uint64_t ms = 1'000'000;
    gyro4all::TriggerTrace t;
    uint64_t now = 1000 * ms;
    std::string line = t.update(now, true, .05f, "R2");
    check(line.empty(), "under 10% is not a hold", line);
    // Pull, then 1 s held with a 2% wobble (no move) and one 4% step (one move), then release.
    for (float v : {.5f, 1.f}) line = t.update(now += 10 * ms, true, v, "R2");
    for (int i = 0; i < 100; ++i) line = t.update(now += 10 * ms, true, i < 50 ? (i % 2 ? .98f : 1.f) : .96f, "R2");
    check(line.empty(), "no line while held", line);
    line = t.update(now += 10 * ms, true, 0, "R2");
    check(line.find("R2 held 1.02 s") != std::string::npos, "hold time", line);
    check(line.find("0.960-1.000 (range 4.0%), 1 moves") != std::string::npos, "range and moves", line);
    // A tap: only the pull.
    line = t.update(now += 10 * ms, true, 1, "L2");
    line = t.update(now += 100 * ms, true, 0, "L2");
    check(line.find("L2 held 0.10 s (shorter than 200 ms") != std::string::npos, "tap", line);
    // Hysteresis: 8% keeps the hold, a lost trigger ends it.
    line = t.update(now += 10 * ms, true, .5f, "L2");
    line = t.update(now += 10 * ms, true, .08f, "L2");
    check(line.empty(), "8% still held", line);
    line = t.update(now += 10 * ms, false, .5f, "L2");
    check(!line.empty(), "unavailable ends the hold", line);
}
