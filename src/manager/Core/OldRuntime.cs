// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

using System.Diagnostics;

namespace Gyro4AllManager.Core;

/// <summary>None, the game's own copy is too old (it can be renamed), or Windows' copy is too old or missing.</summary>
public enum RuntimeProblem { None, Game, Windows }

/// <summary>
/// The Visual C++ runtime that a game gives GyroLib. With one older than 14.40 the mod turns the gyro off (src/core/deps.cpp: same
/// rule). A DLL beside the exe wins over Windows' own; renamed, the game uses Windows' newer one.
/// </summary>
public static class OldRuntime
{
    // The ones that gyrolib.dll imports.
    static readonly string[] Imported = ["msvcp140.dll", "msvcp140_2.dll"];
    /// <summary>Not a plain .bak: Remove gives back only the files that the manager renamed.</summary>
    public const string Suffix = ".gyro4all.bak";
    static readonly Version Needed = new(14, 40);

    static string ExeDir(Game game) => Path.GetDirectoryName(game.Exe)!;

    /// <summary>The problem, and for the game's own copy the names of the files to rename. `version` and `system`: for the tests.</summary>
    public static (RuntimeProblem Problem, List<string> Files) Find(Game game, Func<string, Version?>? version = null, string? system = null)
    {
        // Wine brings its own runtime, and each game has its own prefix: nothing here tells which one the game gets.
        if (Wine.Running) return (RuntimeProblem.None, []);
        version ??= FileVersion;
        system ??= Environment.GetFolderPath(game.X86 ? Environment.SpecialFolder.SystemX86 : Environment.SpecialFolder.System);
        try
        {
            // The ones that Windows has to give: the game has none, or an old one.
            var wanted = Imported.Where(f => Path.Combine(ExeDir(game), f) is var own && (!File.Exists(own) || Old(own))).ToList();
            if (!wanted.All(InWindows)) return (RuntimeProblem.Windows, []);
            if (!wanted.Any(f => File.Exists(Path.Combine(ExeDir(game), f)))) return (RuntimeProblem.None, []);
            // Their old companions (msvcp140_1.dll...) go with them, when Windows has a newer one to take their place.
            return (RuntimeProblem.Game, [.. Directory.EnumerateFiles(ExeDir(game), "msvcp140*.dll").Where(Old).Select(f => Path.GetFileName(f))
                .Where(InWindows).Order(StringComparer.OrdinalIgnoreCase)]);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            Log.Write($"runtime of {game.Name} not checked: {e.Message}");
            return (RuntimeProblem.None, []);
        }

        bool InWindows(string name) => Path.Combine(system, name) is var file && File.Exists(file) && !Old(file);
        // A file that doesn't tell its version isn't judged, as in the mod.
        bool Old(string file) => version(file) is { } found && found < Needed;
    }

    static Version? FileVersion(string file) =>
        FileVersionInfo.GetVersionInfo(file) is { FileMajorPart: > 0 } info ? new(info.FileMajorPart, info.FileMinorPart) : null;

    public static void Rename(Game game, IEnumerable<string> files) => Installer.Guard(game, () =>
    {
        foreach (var file in files)
        {
            var from = Path.Combine(ExeDir(game), file);
            // Over an older copy: the store put the game's file back since then.
            if (File.Exists(from)) File.Move(from, from + Suffix, true);
        }
    });

    /// <summary>Gives the game back the files that Rename took. One that the store already put back stays as it is.</summary>
    internal static void Restore(Game game)
    {
        foreach (var kept in Directory.EnumerateFiles(ExeDir(game), "msvcp140*.dll" + Suffix).ToList())
            if (kept[..^Suffix.Length] is var file && !File.Exists(file)) File.Move(kept, file);
            else File.Delete(kept);
    }
}
