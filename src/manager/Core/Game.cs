// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

using System.Text;

namespace Gyro4AllManager.Core;

public enum Support { No, Probable, Yes }

/// <summary>An installed game and what is in its folder. <see cref="Installer.Refresh"/> fills the install state.</summary>
public sealed class Game
{
    public required string Name { get; init; }
    public required string Store { get; init; }        // Steam, Epic, GOG, Xbox, EA, Ubisoft, Rockstar, Folder, Added
    public required string InstallDir { get; init; }
    public string Launch { get; init; } = "";          // the store's own link that starts the game; "" = start the exe
    public string StoreId { get; init; } = "";         // the store's id of the game: Steam's app id, GOG's product id, Epic's AppName
    public string SteamAppId => Store == "Steam" ? StoreId : "";

    public string Exe { get; set; } = "";
    public string TargetDir { get; set; } = "";        // where Gyro4All goes: next to the exe, or where the game's rule says
    public bool FolderChosenByUser { get; set; }
    public List<string> OtherExes { get; set; } = [];  // the next best guesses, for "Change folder"
    public bool X86 { get; set; }
    public string AntiCheat { get; set; } = "";
    public bool OnlineOnly { get; set; }               // a VAC game: never installed, listed or not
    public TestedGame? Tested { get; set; }
    public InstallRule? Rule { get; set; }
    public bool HasProfile { get; set; }
    public string Engine { get; set; } = "";           // an engine whose unlisted games usually work (ExeFinder.EngineOf), else ""
    public bool HasProbe => Engine is "Unreal Engine" or "Unity";  // Gyro4All's camera probe works in the game

    public string InstalledAs { get; set; } = "";      // the name of our DLL in TargetDir, "" when not installed
    public string InstalledVersion { get; set; } = "";
    public List<string> ForeignDlls { get; set; } = [];  // winmm.dll / version.dll that belong to another mod

    public bool Installed => InstalledAs.Length > 0;
    /// <summary>Listed in GAMES.md, or made with an engine (or shipping with a profile) that usually works, or neither.</summary>
    public Support Support => Tested is not null ? Support.Yes
                              : Installer.Refusal(this).Length == 0 && (Engine.Length > 0 || HasProfile) ? Support.Probable : Support.No;
    public string ExeStem => Path.GetFileNameWithoutExtension(Exe);
}

public static class Text
{
    /// <summary>Letters and digits only, lower case: a store's "BioShock(TM) Remastered" is the list's "BioShock Remastered".</summary>
    public static string Plain(string text)
    {
        var plain = new StringBuilder();
        foreach (var c in text)
            if (char.IsLetterOrDigit(c)) plain.Append(char.ToLowerInvariant(c));
        return plain.ToString();
    }

    public static bool Same(string a, string b) => string.Equals(a, b, StringComparison.OrdinalIgnoreCase);

    public static string FullDir(string dir) => Path.TrimEndingDirectorySeparator(Path.GetFullPath(dir));

    public static bool IsInside(string path, string dir) =>
        Path.GetFullPath(path).StartsWith(FullDir(dir) + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase);
}
