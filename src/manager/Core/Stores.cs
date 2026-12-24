// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

using System.Diagnostics;
using System.Text;
using System.Text.Json;
using Microsoft.Win32;

namespace Gyro4AllManager.Core;

/// <summary>How far a scan is: the game being read, and its place among those found.</summary>
public sealed record ScanStep(string Name, int Number, int Total);

/// <summary>Finds the installed games: the stores' own records, then the user's folders and exes.</summary>
public sealed class Scanner(Catalog catalog, ManagerSettings settings)
{
    // Valve's online games (CS2, Dota 2, TF2, Deadlock): VAC leaves no file to find.
    static readonly HashSet<string> VacApps = ["730", "570", "440", "1422450"];
    // Steam apps that aren't games: redistributables, SteamVR, Steam Linux Runtime, and common tools.
    static readonly HashSet<string> ToolApps = ["228980", "250820", "1070560", "1391110", "1628350", "993090", "908520", "431960", "1173510"];

    readonly List<Game> _found = [];  // what the stores and the user's folders list, not read yet
    readonly List<Game> _games = [];

    /// <summary>`read` gets each game once it is complete: the scan neither changes it nor takes it back later.</summary>
    public List<Game> Scan(IProgress<ScanStep>? progress = null, Action<Game>? read = null)
    {
        var started = Stopwatch.GetTimestamp();
        _found.Clear();
        _games.Clear();
        var delivered = 0;
        // One store's broken or unreadable record must not hide the other stores' games.
        foreach (Action store in (Action[])[Steam, Epic, Gog, Xbox, RegistryStores, UserFolders]) Try(store.Method.Name, store);
        var (slowest, slowestTime) = ("", TimeSpan.Zero);
        // Several at a time: reading the folders is mostly waiting for the disk. One that may be another record of a game before it waits
        // for its turn: that game decides whether it is read at all.
        var slots = new SemaphoreSlim(4);
        var ahead = _found.Select((game, i) => _found.Take(i).Any(g => SameGame(g, game)) ? null : ReadAsync(game, slots)).ToList();
        for (var i = 0; i < _found.Count; ++i)
        {
            var game = _found[i];
            progress?.Report(new(game.Name, i + 1, _found.Count));
            Try(game.Name, () =>
            {
                if (_games.Any(g => SameGame(g, game))) return;
                var (isGame, time) = (ahead[i] ?? ReadAsync(game, slots)).GetAwaiter().GetResult();
                if (isGame) _games.Add(game);
                if (time > slowestTime) (slowest, slowestTime) = (game.Name, time);
            });
            Deliver();
        }
        Try(nameof(UserExes), UserExes);
        Deliver();
        Log.Write($"scan: {_games.Count} games in {Stopwatch.GetElapsedTime(started).TotalMilliseconds:0} ms" +
                  (slowest.Length > 0 ? $", the slowest {slowest} in {slowestTime.TotalMilliseconds:0} ms" : ""));
        return [.. _games.OrderBy(g => g.Name, ByName)];

        void Deliver() { for (; delivered < _games.Count; ++delivered) read?.Invoke(_games[delivered]); }
    }

    /// <summary>The order of the list.</summary>
    public static readonly StringComparer ByName = StringComparer.CurrentCultureIgnoreCase;

    static void Try(string what, Action action)
    {
        try { action(); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or JsonException or System.Security.SecurityException or ArgumentException or InvalidOperationException)
        {
            Log.Write($"scan: {what}: {e.Message}");
        }
    }

    /// <summary>Reads each of a store's records: one that is damaged, or that the store is writing now, doesn't hide the others.</summary>
    public static void EachRecord(string dir, string pattern, Action<string> read)
    {
        foreach (var file in Directory.EnumerateFiles(dir, pattern)) Try(Path.GetFileName(file), () => read(file));
    }

    void Add(string name, string store, string dir, string launch = "", string id = "")
    {
        if (string.IsNullOrWhiteSpace(name) || string.IsNullOrWhiteSpace(dir) || !Directory.Exists(dir)) return;
        dir = Text.FullDir(dir);
        _found.Add(new Game { Name = name.Trim().TrimEnd('™', '®').Trim(), Store = store, InstallDir = dir, Launch = launch, StoreId = id, OnlineOnly = store == "Steam" && VacApps.Contains(id) });
    }

    async Task<(bool IsGame, TimeSpan Time)> ReadAsync(Game game, SemaphoreSlim slots)
    {
        await slots.WaitAsync().ConfigureAwait(false);
        try
        {
            var began = Stopwatch.GetTimestamp();
            var isGame = await Task.Run(() => Describe(game, catalog, settings)).ConfigureAwait(false);
            return (isGame, Stopwatch.GetElapsedTime(began));
        }
        finally { slots.Release(); }
    }

    /// <summary>
    /// One game, two records: a Steam game that its publisher's launcher lists too, maybe by a folder inside (GTA IV), or whose library
    /// has two paths (on Linux ~/.steam/steam is a link to ~/.local/share/Steam).
    /// </summary>
    public static bool SameGame(Game a, Game b)
    {
        if (a.SteamAppId.Length > 0 && a.SteamAppId == b.SteamAppId) return true;
        // Both are whole paths already (Add).
        var (outer, inner) = a.InstallDir.Length <= b.InstallDir.Length ? (a.InstallDir, b.InstallDir) : (b.InstallDir, a.InstallDir);
        return inner.StartsWith(outer, StringComparison.OrdinalIgnoreCase) && (inner.Length == outer.Length || inner[outer.Length] == '\\');
    }

    /// <summary>Finds the game's exe and folder and reads what is installed there. False when the folder holds no game.</summary>
    public static bool Describe(Game game, Catalog catalog, ManagerSettings settings)
    {
        var row = catalog.FindByName(game.Name);
        var found = ExeFinder.Find(game.InstallDir, game.Name, row, catalog);
        game.AntiCheat = found.AntiCheat;
        var chosen = settings.ChosenExes.GetValueOrDefault(game.InstallDir, "");
        game.FolderChosenByUser = File.Exists(chosen);
        var exe = game.FolderChosenByUser ? chosen : found.Exes.FirstOrDefault();
        if (exe is null) return false;
        game.OtherExes = [.. found.Exes.Where(e => !Text.Same(e, exe)).Take(8)];
        UseExe(game, exe, row, catalog);
        return true;
    }

    static void UseExe(Game game, string exe, TestedGame? row, Catalog catalog)
    {
        game.Exe = exe;
        game.X86 = ExeFinder.IsX86(exe);
        game.ProbeEngine = ExeFinder.ProbeEngine(exe);
        game.Tested = row ?? catalog.FindByExe(exe);
        game.HasProfile = catalog.Profiles.Contains(game.ExeStem);
        game.Rule = catalog.RuleFor(exe, exe.Contains("\\steamapps\\", StringComparison.OrdinalIgnoreCase) ? "Steam" : game.Store);
        var dir = Path.GetDirectoryName(exe)!;
        var ruled = game.Rule is { Folder.Length: > 0 } rule ? Path.Combine(dir, rule.Folder) : dir;
        game.TargetDir = !game.FolderChosenByUser && Directory.Exists(ruled) ? ruled : dir;
        Installer.Refresh(game);
    }

    void Steam()
    {
        if (SteamDir() is not { } steam) return;
        var file = Path.Combine(steam, "steamapps", "libraryfolders.vdf");
        var libraries = (File.Exists(file) ? VdfValues(File.ReadAllText(file), "path") : []).Append(steam);
        foreach (var library in libraries.Select(Wine.WindowsPath).Select(Text.FullDir).Distinct(StringComparer.OrdinalIgnoreCase))
        {
            var apps = Path.Combine(library, "steamapps");
            if (!Directory.Exists(apps)) continue;
            EachRecord(apps, "appmanifest_*.acf", manifest =>
            {
                var text = File.ReadAllText(manifest);
                string Value(string key) => VdfValues(text, key).FirstOrDefault() ?? "";
                var (name, id) = (Value("name"), Value("appid"));
                if (Value("installdir").Length == 0 || ToolApps.Contains(id) || name.StartsWith("Proton ") || name.StartsWith("Steam Linux")) return;
                Add(name, "Steam", Path.Combine(apps, "common", Value("installdir")), id.Length > 0 ? "steam://rungameid/" + id : "", id);
            });
        }
    }

    /// <summary>Under Wine, the registry's Steam is the prefix's stand-in, without the user's pictures: the Linux one goes first.</summary>
    public static string? SteamDir() =>
        Wine.Running && Wine.SteamDirs().FirstOrDefault(d => File.Exists(Path.Combine(d, "steamapps", "libraryfolders.vdf"))) is { } linux ? Text.FullDir(linux)
        : Registry.GetValue(@"HKEY_CURRENT_USER\Software\Valve\Steam", "SteamPath", null) is string { Length: > 0 } dir && Directory.Exists(dir) ? Text.FullDir(dir) : null;

    void Epic()
    {
        // The launcher rewritten in 2026 writes no .item for what it installs, only its entry in Windows' list of apps. The games of the
        // former one keep their .item.
        EachKey(@"SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall", (name, key) =>
        {
            var id = Value(key, "EpicAppId");  // namespace:item:AppName
            if (name.StartsWith("EpicGames-") && id.Length > 0 && !IsEpicTool(id.Split(':')[^1], [])) Add(Value(key, "DisplayName"), "Epic", Value(key, "InstallLocation"), EpicLink(id), id.Split(':')[^1]);
        }, RegistryHive.CurrentUser);
        var manifests = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.CommonApplicationData), "Epic", "EpicGamesLauncher", "Data", "Manifests");
        if (!Directory.Exists(manifests)) return;
        EachRecord(manifests, "*.item", file =>
        {
            using var item = JsonDocument.Parse(File.ReadAllText(file));
            string Value(string key) => item.RootElement.TryGetProperty(key, out var v) && v.ValueKind == JsonValueKind.String ? v.GetString()! : "";
            var app = Value("AppName");
            var categories = item.RootElement.TryGetProperty("AppCategories", out var list) && list.ValueKind == JsonValueKind.Array
                ? list.EnumerateArray().Where(c => c.ValueKind == JsonValueKind.String).Select(c => c.GetString()!) : [];
            if (IsEpicTool(app, categories)) return;
            Add(Value("DisplayName"), "Epic", Value("InstallLocation"), app.Length > 0 ? EpicLink(app) : "", app);
        });

        static string EpicLink(string id) => $"com.epicgames.launcher://apps/{Uri.EscapeDataString(id)}?action=launch&silent=true";
    }

    /// <summary>Unreal Engine and its plugins, installed by the same launcher: not games, and very large to look through.</summary>
    public static bool IsEpicTool(string app, IEnumerable<string> categories) =>
        app.StartsWith("UE_", StringComparison.OrdinalIgnoreCase) || categories.Any(c => c.Split('/')[0].ToLowerInvariant() is "engines" or "plugins");

    void Gog() => EachKey(@"SOFTWARE\GOG.com\Games", (id, key) =>
    {
        if (Value(key, "dependsOn").Length == 0) Add(Value(key, "gameName"), "GOG", Value(key, "path"), id: id);  // dependsOn: a DLC
    });

    // Not tested against every launcher version: a missing key only means the game has to come from a folder of the user's.
    void RegistryStores()
    {
        EachKey(@"SOFTWARE\EA Games", (name, key) => Add(name, "EA", Value(key, "Install Dir")));
        EachKey(@"SOFTWARE\Ubisoft\Launcher\Installs", (id, key) =>
        {
            var dir = Value(key, "InstallDir").Replace('/', '\\');
            if (dir.Length > 0) Add(Path.GetFileName(Text.FullDir(dir)), "Ubisoft", dir, $"uplay://launch/{id}/0");
        });
        EachKey(@"SOFTWARE\Rockstar Games", (name, key) =>
        {
            if (name is not ("Launcher" or "Rockstar Games Social Club")) Add(name, "Rockstar", Value(key, "InstallFolder"));
        });
    }

    // The Xbox app marks each drive it installs to with a .GamingRoot file: "RGBX", a count, then the folder in UTF-16.
    void Xbox()
    {
        foreach (var drive in DriveInfo.GetDrives().Where(d => d.DriveType == DriveType.Fixed && d.IsReady))
        {
            var marker = Path.Combine(drive.Name, ".GamingRoot");
            if (!File.Exists(marker) || GamingRoot(File.ReadAllBytes(marker)) is not { } folder) continue;
            var root = Path.Combine(drive.Name, folder);
            if (!Directory.Exists(root)) continue;
            foreach (var dir in Directory.EnumerateDirectories(root))
                if (Directory.Exists(Path.Combine(dir, "Content"))) Add(Path.GetFileName(dir), "Xbox", dir);
        }
    }

    public static string? GamingRoot(byte[] marker)
    {
        if (marker.Length <= 8 || Encoding.ASCII.GetString(marker, 0, 4) != "RGBX") return null;
        var folder = Encoding.Unicode.GetString(marker, 8, (marker.Length - 8) & ~1).Split('\0')[0];
        return folder.Length > 0 ? folder : null;
    }

    void UserFolders()
    {
        foreach (var folder in settings.ScanFolders.Where(Directory.Exists).Select(Text.FullDir))
        {
            // The folder is a game itself when it has an exe; else each folder in it is one.
            if (Directory.EnumerateFiles(folder, "*.exe").Any()) { Add(Path.GetFileName(folder), "Folder", folder); continue; }
            foreach (var dir in Directory.EnumerateDirectories(folder))
            {
                // A library one of the stores already listed (D:\Games\SteamLibrary).
                if (Directory.Exists(Path.Combine(dir, "steamapps"))) continue;
                Add(Path.GetFileName(dir), "Folder", dir);
            }
        }
    }

    void UserExes()
    {
        foreach (var added in settings.AddedExes.Where(File.Exists))
        {
            if (_games.Any(g => Text.IsInside(added, g.InstallDir))) continue;
            var dir = Path.GetDirectoryName(added)!;
            var chosen = settings.ChosenExes.GetValueOrDefault(dir, "");
            var isChosen = File.Exists(chosen);
            var exe = isChosen ? chosen : added;
            var game = new Game { Name = Path.GetFileNameWithoutExtension(exe), Store = "Added", InstallDir = dir, FolderChosenByUser = isChosen };
            game.AntiCheat = ExeFinder.AntiCheatAbove(exe);
            UseExe(game, exe, catalog.FindByExe(exe), catalog);
            _games.Add(game);
        }
    }

    static void EachKey(string path, Action<string, RegistryKey> visit, RegistryHive hive = RegistryHive.LocalMachine)
    {
        using var hiveKey = RegistryKey.OpenBaseKey(hive, RegistryView.Registry32);
        using var root = hiveKey.OpenSubKey(path);
        foreach (var name in root?.GetSubKeyNames() ?? [])
        {
            using var key = root!.OpenSubKey(name);
            if (key is not null) visit(name, key);
        }
    }

    static string Value(RegistryKey key, string name) => key.GetValue(name) as string ?? "";

    /// <summary>The values of a key in Steam's "key" "value" files; a key that opens a block has none.</summary>
    public static List<string> VdfValues(string text, string key)
    {
        var values = new List<string>();
        string? previous = null;
        for (var i = 0; i < text.Length; ++i)
        {
            if (text[i] is '{' or '}') previous = null;
            if (text[i] != '"') continue;
            var token = new StringBuilder();
            for (++i; i < text.Length && text[i] != '"'; ++i)
            {
                if (text[i] == '\\' && i + 1 < text.Length) ++i;
                token.Append(text[i]);
            }
            if (previous is null) { previous = token.ToString(); continue; }
            if (Text.Same(previous, key)) values.Add(token.ToString());
            previous = null;
        }
        return values;
    }

    /// <summary>Steam's own copies of a game's pictures, already on this PC: (cover, banner), "" when missing.</summary>
    public static (string Cover, string Hero) SteamPictures(string steamDir, string appId)
    {
        var cache = Path.Combine(steamDir, "appcache", "librarycache", appId);
        if (appId.Length == 0 || !Directory.Exists(cache)) return ("", "");
        string First(params string[] names) => names.SelectMany(n => Directory.EnumerateFiles(cache, n, SearchOption.AllDirectories)).FirstOrDefault() ?? "";
        return (First("library_600x900.jpg", "library_capsule.jpg"), First("library_hero.jpg", "library_header.jpg", "header.jpg"));
    }
}
