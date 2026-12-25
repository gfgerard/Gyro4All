// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

namespace Gyro4AllManager.Core;

/// <summary>Finds the exe the game really runs, whose folder is where Gyro4All goes.</summary>
public static class ExeFinder
{
    public sealed record Result(List<string> Exes, string AntiCheat);  // best first

    // Folders that never hold the game's exe (and are large).
    static readonly HashSet<string> SkipDirs = new(StringComparer.OrdinalIgnoreCase)
    {
        "paks", "movies", "_commonredist", "commonredist", "redist", "redistributables", "directx", "dotnet",
        "prerequisites", "extras", "__installer", "streamingassets", "localization", "shaders", "saved", "logs", "node_modules",
    };
    // What an anti-cheat's folder name holds, as Text.Plain leaves it: "EasyAntiCheat_EOS", "AntiCheatExpert", "XIGNCODE3".
    static readonly string[] AntiCheatWords = ["anticheat", "battleye", "gameguard", "xigncode", "blackcipher"];
    static bool IsAntiCheat(string folder) => Text.Plain(folder) is var plain && AntiCheatWords.Any(plain.Contains);
    static readonly string[] ToolWords =
    [
        "unins", "crash", "setup", "redist", "launcher", "helper", "cefprocess", "cefsub", "webview", "install", "vc_", "prereq",
        "dotnet", "touchup", "cleanup", "activation", "anticheat", "battleye", "subprocess", "start_protected_game", "vconsole",
        "report", "server", "editor", "benchmark", "pbsvc",
    ];
    const int MaxDepth = 7;

    public static Result Find(string installDir, string gameName, TestedGame? row, Catalog catalog)
    {
        var found = new List<(string Exe, int Rank, long Size)>();
        var antiCheat = "";
        string[] hints = [Text.Plain(gameName), Text.Plain(Path.GetFileName(Text.FullDir(installDir)))];
        Walk(new DirectoryInfo(installDir), 0);
        var ranked = found.OrderByDescending(f => f.Rank).ThenByDescending(f => f.Size).Select(f => f.Exe).ToList();
        return new(ranked, antiCheat);

        void Walk(DirectoryInfo dir, int depth)
        {
            FileSystemInfo[] entries;
            try { entries = dir.GetFileSystemInfos(); }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { return; }
            foreach (var entry in entries)
            {
                if (entry is DirectoryInfo sub)
                {
                    if (IsAntiCheat(sub.Name)) antiCheat = sub.Name;
                    else if (depth < MaxDepth && !SkipDirs.Contains(sub.Name) && !IsLink(sub) &&
                             !sub.Name.EndsWith("_Data", StringComparison.OrdinalIgnoreCase))
                        Walk(sub, depth + 1);
                }
                else if (entry is FileInfo file && file.Extension.Equals(".exe", StringComparison.OrdinalIgnoreCase))
                {
                    var name = file.Name.ToLowerInvariant();
                    if (name == "start_protected_game.exe" || name.EndsWith("_be.exe") || name.Contains("anticheat")) antiCheat = file.Name;
                    if (Rank(file) is var rank and > 0) found.Add((file.FullName, rank, file.Length));
                }
            }
        }

        // A link can lead out of the game, or back into it. LinkTarget opens the folder: only for those marked as something special, which
        // a cloud drive's folders are too. Wine marks Linux's links, but may not tell where they lead.
        static bool IsLink(DirectoryInfo sub) => sub.Attributes.HasFlag(FileAttributes.ReparsePoint) && (Wine.Running || sub.LinkTarget is not null);

        int Rank(FileInfo file)
        {
            var dir = file.DirectoryName!;
            var stem = Path.GetFileNameWithoutExtension(file.Name);
            // The folder GAMES.md names decides between two copies of the exe (ELEX II's DirectX 11 copy, Win32 and Win64).
            var inNamedFolder = row is not null && row.Folders.Any(f => (dir + "\\").EndsWith("\\" + f + "\\", StringComparison.OrdinalIgnoreCase)) ? 5 : 0;
            if (row is not null && row.Exes.Any(e => Text.Same(e, file.Name))) return 100 + inNamedFolder;
            if (catalog.KnowsExe(file.Name)) return 90;
            if (ToolWords.Any(w => file.Name.Contains(w, StringComparison.OrdinalIgnoreCase))) return 0;
            if (inNamedFolder > 0) return 85;
            var win32 = Text.Same(Path.GetFileName(dir), "Win32") ? -1 : 0;  // a 64-bit build beside it is the one people play
            if (stem.EndsWith("-Shipping", StringComparison.OrdinalIgnoreCase)) return 80 + win32;
            // Unreal games with a renamed exe: the one at the top is a small starter (BendGame.exe / Binaries\Win64\DaysGone.exe).
            if (Text.Same(Path.GetFileName(Path.GetDirectoryName(dir) ?? ""), "Binaries")) return 70 + win32;
            if (Directory.Exists(Path.Combine(dir, stem + "_Data"))) return 60;
            var plain = Text.Plain(stem);
            return plain.Length >= 4 && hints.Any(h => h.Contains(plain) || (h.Length >= 4 && plain.Contains(h))) ? 40 : 10;
        }
    }

    /// <summary>"Unreal Engine" (4 and 5), "Unreal Engine 3" or "Unity" by the files around the exe, "" for any other engine.</summary>
    public static string EngineOf(string exe)
    {
        var dir = Path.GetDirectoryName(exe)!;
        var stem = Path.GetFileNameWithoutExtension(exe);
        if (File.Exists(Path.Combine(dir, "UnityPlayer.dll")) || Directory.Exists(Path.Combine(dir, stem + "_Data"))) return "Unity";
        if (stem.EndsWith("-Shipping", StringComparison.OrdinalIgnoreCase)) return "Unreal Engine";
        // <root>\Binaries\Win64\<exe>, with <root>\Content\Paks, or in Unreal Engine 3 <root>\<Game>\CookedPC* (as src/engines/unrealEngine3 looks for it).
        var binaries = Path.GetDirectoryName(dir);
        if (!Text.Same(Path.GetFileName(binaries) ?? "", "Binaries")) return "";
        var root = Path.GetDirectoryName(binaries)!;
        if (Directory.Exists(Path.Combine(root, "Content", "Paks"))) return "Unreal Engine";
        // These options skip what can't be read.
        var options = new EnumerationOptions();
        return Directory.EnumerateDirectories(root, "*", options).Any(sub => Directory.EnumerateDirectories(sub, "CookedPC*", options).Any()) ? "Unreal Engine 3" : "";
    }

    /// <summary>Anti-cheat folders sit at the game's root, above an exe the user picked by hand.</summary>
    public static string AntiCheatAbove(string exe)
    {
        // Other games' anti-cheats install their services in Program Files itself.
        string[] shared = [Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles), Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86)];
        var dir = Path.GetDirectoryName(exe);
        for (var level = 0; level < 4 && dir is not null && Path.GetDirectoryName(dir) is not null; ++level, dir = Path.GetDirectoryName(dir))
        {
            if (shared.Any(s => Text.Same(s, dir))) break;
            // These options also skip what can't be read.
            if (Directory.EnumerateDirectories(dir, "*", new EnumerationOptions { AttributesToSkip = 0 }).Select(d => Path.GetFileName(d)).FirstOrDefault(IsAntiCheat) is { } name) return name;
        }
        return "";
    }

    public static bool IsX86(string exe)
    {
        try
        {
            using var reader = new BinaryReader(new FileStream(exe, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete));
            reader.BaseStream.Position = 0x3C;
            reader.BaseStream.Position = reader.ReadUInt32() + 4;
            return reader.ReadUInt16() == 0x14C;
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { return false; }
    }
}
