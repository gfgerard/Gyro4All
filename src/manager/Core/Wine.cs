// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

using System.Runtime.InteropServices;

namespace Gyro4AllManager.Core;

/// <summary>The manager under Wine or Proton: the real Steam is outside the prefix, at Z:, and games need a launch option to load a DLL of their folder.</summary>
public static partial class Wine
{
    /// <summary>"" on Windows.</summary>
    public static string Version { get; } = ReadVersion();
    public static bool Running => Version.Length > 0;

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)] delegate IntPtr GetVersion();

    static string ReadVersion() =>
        NativeLibrary.TryGetExport(NativeLibrary.Load("ntdll.dll"), "wine_get_version", out var export)
            ? Marshal.PtrToStringAnsi(Marshal.GetDelegateForFunctionPointer<GetVersion>(export)()) ?? "?" : "";

    /// <summary>A Linux path as programs under Wine see it; any other path as it is.</summary>
    public static string WindowsPath(string path) => path.StartsWith('/') ? "Z:" + path.Replace('/', '\\') : path;

    /// <summary>Where the Linux Steam can be, the best first: what Proton says, then each user's usual places (also Flatpak's).</summary>
    public static IEnumerable<string> SteamDirs()
    {
        if (Environment.GetEnvironmentVariable("STEAM_COMPAT_CLIENT_INSTALL_PATH") is { Length: > 0 } proton) yield return WindowsPath(proton);
        if (!Directory.Exists(@"Z:\home")) yield break;
        foreach (var home in Directory.EnumerateDirectories(@"Z:\home"))
        {
            yield return Path.Combine(home, @".local\share\Steam");
            yield return Path.Combine(home, @".var\app\com.valvesoftware.Steam\.local\share\Steam");
        }
    }

    /// <summary>
    /// The Steam launch options a game needs: the override makes Wine load the mod, not its own winmm.dll or version.dll; the other
    /// two let the game see the real controller, with its gyro, and not only Steam's virtual one. Both are needed for that.
    /// </summary>
    public static string LaunchOptions(string dll) => $"PROTON_ENABLE_HIDRAW=1 SDL_GAMECONTROLLER_IGNORE_DEVICES= WINEDLLOVERRIDES=\"{Path.GetFileNameWithoutExtension(dll).ToLowerInvariant()}=n,b\" %command%";

    /// <summary>A Steam game's own %LOCALAPPDATA%: each game has its prefix beside its library's games. "" for other games.</summary>
    public static string GameLocalAppData(string installDir, string appId)
    {
        if (appId.Length == 0 || Path.GetDirectoryName(Path.GetDirectoryName(installDir)) is not { } steamapps) return "";
        return Path.Combine(steamapps, "compatdata", appId, @"pfx\drive_c\users\steamuser\AppData\Local");
    }
}
