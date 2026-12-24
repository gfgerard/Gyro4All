// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// CrashLog=1 in Gyro4All.ini (a diagnostic, off by default): the exceptions that end a game (access violations, stack
// overflows, illegal instructions, heap corruption) are logged when raised, before any handler sees them, with the
// faulting code's module+offset and the module addresses on the thread's stack. For crashes that leave no dump or WER
// report (Far Cry 4 with the settings panel, MODLOG 2026-12-05). First-chance: some are handled afterwards (Gyro4All's
// own guarded reads among them), so a logged exception isn't always the crash; the last lines before the log ends are.
namespace gyro4all::crashlog {

void start();

}  // namespace gyro4all::crashlog
