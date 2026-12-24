// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

namespace Gyro4AllManager.Core;

/// <summary>
/// A game's pictures that a launcher already keeps on this PC: (cover, banner), "" when none. Nothing is downloaded.
/// Steam's library cache; GOG Galaxy's web cache, listed in its database; Heroic's image cache, named by the SHA-256 of
/// each picture's address in its libraries. The Xbox app's and the Epic launcher's caches don't say which game a picture
/// is of. Read once per scan.
/// </summary>
public sealed class Pictures
{
    readonly string? _steam = Quietly("Steam", Scanner.SteamDir, null);
    readonly Dictionary<string, (string Cover, string Hero)> _galaxy = Galaxy();
    readonly List<HeroicGame> _heroic = Heroic();

    public record HeroicGame(string Id, string InstallDir, string Cover, string Hero);

    public (string Cover, string Hero) For(Game game)
    {
        if (game.SteamAppId.Length > 0 && _steam is not null && Quietly(game.Name, () => Scanner.SteamPictures(_steam, game.SteamAppId), (Cover: "", Hero: "")) is var steam && (steam.Cover.Length > 0 || steam.Hero.Length > 0)) return steam;
        if (game.Store == "GOG" && _galaxy.TryGetValue("gog_" + game.StoreId, out var galaxy)) return galaxy;
        // Heroic's own installs, or a game of the Epic or GOG launcher that the user also has in Heroic.
        var heroic = _heroic.FirstOrDefault(h => Text.Same(h.InstallDir, game.InstallDir))
                     ?? (game.Store is "Epic" or "GOG" && game.StoreId.Length > 0 ? _heroic.FirstOrDefault(h => h.Id == game.StoreId) : null);
        return heroic is null ? ("", "") : (heroic.Cover, heroic.Hero);
    }

    static T Quietly<T>(string what, Func<T> read, T none)
    {
        try { return read(); }
        catch (Exception e)
        {
            Log.Write($"pictures of {what}: {e.Message}");
            return none;
        }
    }

    static Dictionary<string, (string, string)> Galaxy() => Quietly("GOG Galaxy", () =>
    {
        var galaxy = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.CommonApplicationData), "GOG.com", "Galaxy");
        var database = Path.Combine(galaxy, "storage", "galaxy-2.0.db");
        var cache = Path.Combine(galaxy, "webcache");
        var found = new Dictionary<string, (string, string)>();
        if (!File.Exists(database) || !Directory.Exists(cache)) return found;
        // The files are under webcache\<user>\generic\<a number that isn't the row's>\: each name is unique.
        var files = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase);
        foreach (var file in Directory.EnumerateFiles(cache, "*", SearchOption.AllDirectories)) files.TryAdd(Path.GetFileName(file), file);
        var rows = Sqlite.Rows(database, """
            SELECT w.releaseKey, t.type, r.filename FROM WebCache w
            JOIN WebCacheResources r ON r.webCacheId = w.id JOIN WebCacheResourceTypes t ON t.id = r.webCacheResourceTypeId
            WHERE t.type IN ('verticalCover', 'background')
            """, 3);
        foreach (var game in rows.GroupBy(r => r[0]))
        {
            string File(string type) => game.Where(r => r[1] == type).Select(r => files.GetValueOrDefault(r[2], "")).FirstOrDefault(f => f.Length > 0) ?? "";
            found[game.Key] = (File("verticalCover"), File("background"));
        }
        return found;
    }, []);

    static List<HeroicGame> Heroic() => Quietly("Heroic", () =>
    {
        var heroic = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "heroic");
        var cache = Path.Combine(heroic, "images-cache");
        var found = new List<HeroicGame>();
        if (!Directory.Exists(cache)) return found;
        foreach (var (file, list) in (ReadOnlySpan<(string, string)>)[("legendary_library.json", "library"), ("gog_library.json", "games"), ("nile_library.json", "library")])
            found.AddRange(Quietly(file, () => HeroicLibrary(Path.Combine(heroic, "store_cache", file), list, cache), []));
        return found;
    }, []);

    /// <summary>One of Heroic's libraries: art_square is the tall cover, art_background or art_cover the wide one.</summary>
    public static List<HeroicGame> HeroicLibrary(string file, string list, string cache)
    {
        var found = new List<HeroicGame>();
        if (!File.Exists(file)) return found;
        using var json = JsonDocument.Parse(File.ReadAllText(file));
        if (!json.RootElement.TryGetProperty(list, out var games) || games.ValueKind != JsonValueKind.Array) return found;
        foreach (var game in games.EnumerateArray())
        {
            string Value(JsonElement e, string key) => e.ValueKind == JsonValueKind.Object && e.TryGetProperty(key, out var v) && v.ValueKind == JsonValueKind.String ? v.GetString()! : "";
            string Cached(params string[] keys) => keys.Select(k => Value(game, k)).Where(u => u.Length > 0)
                .Select(u => Path.Combine(cache, HeroicName(u))).FirstOrDefault(File.Exists) ?? "";
            var dir = Value(game.TryGetProperty("install", out var install) ? install : default, "install_path");
            var item = new HeroicGame(Value(game, "app_name"), dir.Length > 0 ? Text.FullDir(dir) : "", Cached("art_square"), Cached("art_background", "art_cover"));
            if (item.Cover.Length > 0 || item.Hero.Length > 0) found.Add(item);
        }
        return found;
    }

    /// <summary>Heroic's file name for a picture: the SHA-256 of its address, in lowercase hex.</summary>
    public static string HeroicName(string url) => Convert.ToHexStringLower(SHA256.HashData(Encoding.UTF8.GetBytes(url)));

    /// <summary>Read-only queries through Windows' own SQLite (winsqlite3.dll, Windows 10 and later): no library to ship.</summary>
    static class Sqlite
    {
        const string Dll = "winsqlite3.dll";
        [DllImport(Dll, CallingConvention = CallingConvention.StdCall)] static extern int sqlite3_open_v2(byte[] file, out nint db, int flags, nint vfs);
        [DllImport(Dll, CallingConvention = CallingConvention.StdCall)] static extern int sqlite3_close(nint db);
        [DllImport(Dll, CallingConvention = CallingConvention.StdCall)] static extern int sqlite3_prepare_v2(nint db, byte[] sql, int bytes, out nint statement, nint tail);
        [DllImport(Dll, CallingConvention = CallingConvention.StdCall)] static extern int sqlite3_step(nint statement);
        [DllImport(Dll, CallingConvention = CallingConvention.StdCall)] static extern nint sqlite3_column_text(nint statement, int column);
        [DllImport(Dll, CallingConvention = CallingConvention.StdCall)] static extern int sqlite3_finalize(nint statement);
        const int ReadOnly = 1, Uri = 0x40, Row = 100;

        static byte[] Utf8(string text) => Encoding.UTF8.GetBytes(text + "\0");

        public static List<string[]> Rows(string file, string sql, int columns)
        {
            // A URI with mode=ro: the launcher may have the database open, and we never write to it.
            var uri = "file:///" + file.Replace('\\', '/').Replace("%", "%25").Replace("?", "%3f").Replace("#", "%23") + "?mode=ro";
            if (sqlite3_open_v2(Utf8(uri), out var db, ReadOnly | Uri, 0) != 0) { sqlite3_close(db); throw new IOException("can't open " + Path.GetFileName(file)); }
            try
            {
                if (sqlite3_prepare_v2(db, Utf8(sql), -1, out var statement, 0) != 0) throw new IOException("unknown layout of " + Path.GetFileName(file));
                try
                {
                    var rows = new List<string[]>();
                    while (sqlite3_step(statement) == Row)
                        rows.Add([.. Enumerable.Range(0, columns).Select(c => Marshal.PtrToStringUTF8(sqlite3_column_text(statement, c)) ?? "")]);
                    return rows;
                }
                finally { sqlite3_finalize(statement); }
            }
            finally { sqlite3_close(db); }
        }
    }
}
