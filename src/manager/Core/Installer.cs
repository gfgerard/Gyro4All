// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

using System.Diagnostics;
using System.Globalization;
using System.Text;
using System.Text.RegularExpressions;
using static Gyro4AllManager.Core.Texts;

namespace Gyro4AllManager.Core;

/// <summary>A reason not to go on, worded for the user.</summary>
public sealed class UserError(string message, bool needsAdmin = false) : Exception(message)
{
    public bool NeedsAdmin { get; } = needsAdmin;
}

/// <summary>Which settings a game starts with. An update always keeps them.</summary>
public enum InstallSettings { Keep, Preset, Clean }

/// <summary>
/// Installs and removes Gyro4All in a game's folder, with the rules of tools/deploy-gyro4all.sh: never over another mod's
/// DLL, only one copy of ours per folder, the 32-bit build for a 32-bit exe.
/// </summary>
public static partial class Installer
{
    public const string Asi = "gyro4all.asi";
    public static readonly string[] Names = ["winmm.dll", "version.dll", Asi];
    static readonly string[] SettingsFiles = ["Gyro4All.ini", "gyrolib.ini"];
    // Gyro4All.ini keys that answer for one game: they don't go into a preset.
    static readonly HashSet<string> PerGameKeys = new(StringComparer.OrdinalIgnoreCase)
        { "Engine", "WriteWatch", "Probe", "StickCamera", "ZoomReferenceFOV", "ZoomSource", "ZoomLevelsFOV", "XInput" };

    public const int VersionPiece = 1 << 16;

    /// <summary>The version in one of our DLLs ("Gyro4All x.y.z in ", or GyroUE, the former name); "" for any other file.</summary>
    public static string VersionOf(string dll)
    {
        try
        {
            if (new FileInfo(dll) is not { Exists: true, Length: < 64 << 20 }) return "";
            // In pieces: whole files of several MB for each game leave hundreds of MB of garbage after a scan. Each piece
            // starts with the end of the one before, for a mark that is cut between them.
            using var file = File.OpenRead(dll);
            var (bytes, text) = (new byte[VersionPiece], new char[VersionPiece]);
            for (var kept = 0; ;)
            {
                var read = file.ReadAtLeast(bytes.AsSpan(kept), VersionPiece - kept, throwOnEndOfStream: false);
                if (read == 0) return "";
                var length = kept + read;
                Encoding.Latin1.GetChars(bytes, 0, length, text, 0);
                foreach (var found in OurMark().EnumerateMatches(text.AsSpan(0, length)))
                    return OurMark().Match(new string(text, found.Index, found.Length)).Groups[1].Value;
                kept = Math.Min(length, 64);
                bytes.AsSpan(length - kept, kept).CopyTo(bytes);
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { return ""; }
    }

    [GeneratedRegex(@"(?:Gyro4All|GyroUE) (\d+\.\d+\.\d+) in ")] private static partial Regex OurMark();

    public static void Refresh(Game game)
    {
        (game.InstalledAs, game.InstalledVersion, game.ForeignDlls) = ("", "", []);
        foreach (var name in Names)
        {
            var file = Path.Combine(game.TargetDir, name);
            if (!File.Exists(file)) continue;
            var version = VersionOf(file);
            if (version.Length == 0) game.ForeignDlls.Add(name);
            else if (!game.Installed) (game.InstalledAs, game.InstalledVersion) = (name, version);
        }
    }

    /// <summary>
    /// The DLL in this folder that is an ASI loader (its version information says so, whatever its name), "" if none. Opens every DLL
    /// there, which is slow the first time (disk, antivirus): only for a game that gets the .asi, never for the whole list.
    /// </summary>
    public static string FindAsiLoader(string dir)
    {
        try
        {
            foreach (var dll in Directory.EnumerateFiles(dir, "*.dll"))
            {
                var info = FileVersionInfo.GetVersionInfo(dll);
                if (AsiMark().IsMatch($"{info.ProductName}|{info.FileDescription}|{info.InternalName}")) return Path.GetFileName(dll);
            }
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        return "";
    }

    [GeneratedRegex(@"\bASI[- ]?Loader", RegexOptions.IgnoreCase)] private static partial Regex AsiMark();

    /// <summary>The name to offer: the one in use, the game's rule, else the first that no other mod holds.</summary>
    public static string DefaultName(Game game) => game.Installed ? game.InstalledAs : RecommendedName(game);

    /// <summary>
    /// Never a name another mod holds while one is free. With the rule's name taken it is the .asi: the rule is there because the
    /// game doesn't load the usual DLL.
    /// </summary>
    public static string RecommendedName(Game game) =>
        game.Rule is { InstallAs.Length: > 0 } rule && !game.ForeignDlls.Contains(Asi) ? (RuleNameTaken(game) ? Asi : rule.InstallAs)
        : !game.ForeignDlls.Contains("winmm.dll") ? "winmm.dll"
        : !game.ForeignDlls.Contains("version.dll") ? "version.dll"
        : Asi;

    /// <summary>The game's rule asks for a name that another mod holds.</summary>
    public static bool RuleNameTaken(Game game) => game.Rule is { InstallAs.Length: > 0 } rule && game.ForeignDlls.Contains(rule.InstallAs);

    /// <summary>Why this game can't have Gyro4All, "" if it can. A listed game with anti-cheat only needs the user's OK.</summary>
    public static string Refusal(Game game) =>
        game.OnlineOnly ? Tr("This is an online game protected by VAC. Gyro4All is for offline single-player games only.")
        : game.AntiCheat.Length > 0 && game.Tested is null ? TrF($"This game ships anti-cheat ({game.AntiCheat}) and isn't in the supported list. Gyro4All is for offline single-player games without anti-cheat only.")
        : "";

    /// <summary>The payload's files, one per line, written by tools/package-manager.sh.</summary>
    const string PayloadList = "files.txt";

    public static string PayloadProblem => Tr("The manager's payload folder is missing or incomplete. Extract the whole manager zip again and start the manager from there. If files go missing again, check that your antivirus didn't remove them.");

    /// <summary>The files that the payload should have and doesn't, from its folder. Only the list when that one is missing.</summary>
    public static List<string> MissingFiles(string payloadRoot)
    {
        var list = Path.Combine(payloadRoot, PayloadList);
        if (!File.Exists(list)) return [PayloadList];
        return [.. File.ReadLines(list).Where(l => l.Length > 0).Select(l => l.Replace('/', '\\')).Where(f => !File.Exists(Path.Combine(payloadRoot, f)))];
    }

    /// <summary>Returns the name of the copy kept of a profile that differed from the shipped one, "" if none was replaced.</summary>
    public static string Install(Game game, string payloadRoot, string name, string presetDir, InstallSettings settings)
    {
        if (Refusal(game) is { Length: > 0 } refusal) throw new UserError(refusal);
        if (!Names.Contains(name)) throw new ArgumentException(name);
        var payload = Path.Combine(payloadRoot, game.X86 ? "x86" : "x64");
        // The other architecture's files aren't needed. Without the list nobody knows what is missing.
        if (!File.Exists(Path.Combine(payload, "winmm.dll")) || !File.Exists(Path.Combine(payloadRoot, PayloadList))
            || MissingFiles(payloadRoot).Any(f => f.StartsWith($"{Path.GetFileName(payload)}\\", StringComparison.Ordinal)))
            throw new UserError(PayloadProblem);
        Refresh(game);
        var dir = game.TargetDir;
        var target = Path.Combine(dir, name);
        if (File.Exists(target) && VersionOf(target).Length == 0)
            throw new UserError(TrF($"Another mod already uses {name} in this game's folder. Choose another name and install again."));
        var from = settings == InstallSettings.Preset ? UsablePreset(presetDir) : null;
        var keptProfile = "";
        Guard(game, () =>
        {
            var mod = Path.Combine(dir, "Gyro4All");
            keptProfile = KeepEditedProfile(game, payload, mod);
            var source = Path.Combine(payload, "Gyro4All");
            foreach (var file in Directory.EnumerateFiles(source, "*", SearchOption.AllDirectories))
            {
                var to = Path.Combine(mod, Path.GetRelativePath(source, file));
                Directory.CreateDirectory(Path.GetDirectoryName(to)!);
                File.Copy(file, to, true);
            }
            if (settings != InstallSettings.Keep) ReplaceSettings(ModDir(game), from);
            // The DLL goes last: without its folder it would start a half-installed mod. Only then our copy under
            // another name goes, so a failure never leaves the game without the one that worked.
            File.Copy(Path.Combine(payload, "winmm.dll"), target, true);
            RemoveDlls(dir, except: name);
        });
        return keptProfile;
    }

    /// <summary>Gyro4All is in the game, older than the manager's, and may stay there.</summary>
    public static bool CanUpdate(Game game, string payloadVersion) => Refusal(game).Length == 0 && CompareInstalled(game, payloadVersion) < 0;

    /// <summary>The game's Gyro4All against the manager's: below 0 older, above 0 newer, 0 the same or one of them unknown.</summary>
    public static int CompareInstalled(Game game, string payloadVersion) =>
        Version.TryParse(game.InstalledVersion, out var installed) && Version.TryParse(payloadVersion, out var ours) ? installed.CompareTo(ours) : 0;

    /// <summary>Updates each game under the name it has, keeping its settings. One that fails doesn't stop the others.</summary>
    public static List<(Game Game, UserError Error)> UpdateAll(IReadOnlyList<Game> games, string payloadRoot, IProgress<Game>? progress = null)
    {
        var failed = new List<(Game, UserError)>();
        foreach (var game in games)
        {
            progress?.Report(game);
            Refresh(game);
            if (!game.Installed) continue;  // removed by hand since the list was made
            try { Install(game, payloadRoot, game.InstalledAs, "", InstallSettings.Keep); }
            catch (UserError e) { failed.Add((game, e)); }
        }
        return failed;
    }

    // The camera probe writes what it learns into the game's profile, and users edit it; the shipped one replaces it.
    static string KeepEditedProfile(Game game, string payload, string mod)
    {
        var profile = Path.Combine(mod, "profiles", game.ExeStem + ".ini");
        var shipped = Path.Combine(payload, "Gyro4All", "profiles", game.ExeStem + ".ini");
        if (!File.Exists(profile) || !File.Exists(shipped) || SameContent(profile, shipped)) return "";
        var backup = BackupOf(profile);
        File.Copy(profile, backup, true);
        return Path.GetFileName(backup);
    }

    /// <summary>Where a file's copy goes: .bak, .2.bak, .3.bak... Never over an older copy, unless it has the same content.</summary>
    static string BackupOf(string file)
    {
        var backup = file + ".bak";
        for (var n = 2; File.Exists(backup) && !SameContent(file, backup); ++n) backup = $"{file}.{n}.bak";
        return backup;
    }

    static bool SameContent(string a, string b) => File.ReadAllBytes(a).AsSpan().SequenceEqual(File.ReadAllBytes(b));

    static void RemoveDlls(string dir, string except = "")
    {
        foreach (var name in Names)
        {
            var file = Path.Combine(dir, name);
            if (name != except && VersionOf(file).Length > 0) File.Delete(file);
        }
    }

    public static void Remove(Game game, bool keepSettings) => Guard(game, () =>
    {
        RemoveDlls(game.TargetDir);
        OldRuntime.Restore(game);
        var mod = Path.Combine(game.TargetDir, "Gyro4All");
        if (!keepSettings && Directory.Exists(mod)) Directory.Delete(mod, true);
    });

    internal static void Guard(Game game, Action change)
    {
        try { change(); }
        catch (UnauthorizedAccessException)
        {
            // Windows says "access denied" both for a folder that needs an administrator and for a DLL in use.
            throw new UserError(TrF($"Windows refused to change {game.TargetDir}. Close the game and try again; if it is closed, the folder needs administrator rights."), needsAdmin: true);
        }
        catch (IOException e) { throw new UserError(TrF($"Could not change the files in {game.TargetDir}: {e.Message} Close the game and try again.")); }
        finally { Refresh(game); }
    }

    /// <summary>Where the mod keeps the game's settings and logs: beside its DLL, or its fallback for read-only folders.</summary>
    public static string ModDir(Game game)
    {
        var local = Path.Combine(game.TargetDir, "Gyro4All");
        if (File.Exists(Path.Combine(local, "Gyro4All.ini")) || File.Exists(Path.Combine(local, "Gyro4All.log"))) return local;
        var localAppData = Wine.Running ? Wine.GameLocalAppData(game.InstallDir, game.SteamAppId) : Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
        if (localAppData.Length == 0) return local;
        var fallback = Path.Combine(localAppData, "Gyro4All", game.ExeStem);
        return File.Exists(Path.Combine(fallback, "Gyro4All.log")) ? fallback : local;
    }

    public static bool HasSettings(string dir) => SettingsFiles.Any(f => File.Exists(Path.Combine(dir, f)));

    // Without `from` the mod creates both files again, with its own defaults, on the next start. The replaced ones stay as .bak.
    static void ReplaceSettings(string dir, string? from)
    {
        Directory.CreateDirectory(dir);
        foreach (var ini in SettingsFiles)
        {
            var file = Path.Combine(dir, ini);
            if (File.Exists(file)) File.Move(file, BackupOf(file), true);
            if (from is not null && File.Exists(Path.Combine(from, ini))) File.Copy(Path.Combine(from, ini), file);
        }
    }

    /// <summary>Copies a game's settings to a preset's folder, for other games.</summary>
    public static void SaveSettings(Game game, string presetDir)
    {
        var from = ModDir(game);
        if (!HasSettings(from))
            throw new UserError(Tr("This game has no settings yet. Install Gyro4All, start the game once, set it up with F10, then try again."));
        Directory.CreateDirectory(presetDir);
        foreach (var ini in SettingsFiles)
        {
            var (source, saved) = (Path.Combine(from, ini), Path.Combine(presetDir, ini));
            // Latin-1 both ways: the bytes stay as the mod wrote them. A file this game lacks doesn't stay from another game.
            if (File.Exists(source)) File.WriteAllText(saved, WithoutPerGameKeys(File.ReadAllText(source, Encoding.Latin1)), Encoding.Latin1);
            else File.Delete(saved);
        }
    }

    public static string WithoutPerGameKeys(string ini) =>
        string.Concat(Lines().Matches(ini).Select(m => m.Value).Where(line => !(line.IndexOf('=') is var at and > 0 && PerGameKeys.Contains(line[..at].Trim()))));

    [GeneratedRegex(@"[^\n]*\n|[^\n]+$")] private static partial Regex Lines();

    /// <summary>
    /// The game still has the preset's values. The mod writes its files again, so the text may differ; what it adds by itself (new
    /// settings, a controller's calibration) doesn't count.
    /// </summary>
    public static bool SameSettings(string presetDir, string dir)
    {
        foreach (var ini in SettingsFiles)
        {
            var (preset, game) = (Values(Path.Combine(presetDir, ini)), Values(Path.Combine(dir, ini)));
            if (preset.Any(p => !SameValue(p.Value, game.GetValueOrDefault(p.Key, "")))) return false;
        }
        return true;

        static Dictionary<string, string> Values(string file)
        {
            var values = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
            try
            {
                foreach (var line in File.Exists(file) ? File.ReadLines(file, Encoding.Latin1) : [])
                    if (line.Trim() is { Length: > 0 } text && text[0] is not (';' or '#' or '[') && text.IndexOf('=') is var at and > 0 && text[..at].Trim() is var key &&
                        !PerGameKeys.Contains(key) && key != "schema" && !key.StartsWith("calibration.device.", StringComparison.OrdinalIgnoreCase))
                        values[key] = text[(at + 1)..].Trim();
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { Log.Write($"settings not compared: {e.Message}"); }
            return values;
        }

        static bool SameValue(string a, string b) =>
            Text.Same(a, b) || double.TryParse(a, CultureInfo.InvariantCulture, out var x) && double.TryParse(b, CultureInfo.InvariantCulture, out var y) && Math.Abs(x - y) < 1e-6;
    }

    static string UsablePreset(string dir) => HasSettings(dir) ? dir : throw new UserError(Tr("This preset's files are missing. Delete it and save it again."));

    public static void ApplySettings(Game game, string presetDir)
    {
        if (!game.Installed) throw new UserError(Tr("Install Gyro4All in this game first."));
        Guard(game, () => ReplaceSettings(ModDir(game), UsablePreset(presetDir)));
    }
}
