// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

using System.Text.Json;
using System.Text.RegularExpressions;

namespace Gyro4AllManager.Core;

/// <summary>A working row of docs/GAMES.md. Exes and Folders: what its notes name in backticks.</summary>
/// StatusCell and NotesCell: the cells as GAMES.md has them, for Catalog.Shown.
public sealed record TestedGame(string Name, string Status, string Engine, string Notes, List<string> Exes, List<string> Folders,
                                string StatusCell = "", string NotesCell = "");

/// <summary>
/// How one game must be installed when the defaults (winmm.dll, next to the exe) don't work: games.json, the
/// machine-readable side of GAMES.md's notes.
/// </summary>
public sealed record InstallRule
{
    public required string Exe { get; init; }
    public string InstallAs { get; init; } = "";     // version.dll or gyro4all.asi
    public string Folder { get; init; } = "";        // relative to the exe's folder
    public string ExceptStore { get; init; } = "";   // the rule doesn't hold for this store's version
    public string AsiLoaderName { get; init; } = ""; // the DLL name the ASI loader needs in this game
}

/// <summary>What the manager knows about games: GAMES.md and the profiles of its payload, and games.json.</summary>
public sealed partial class Catalog
{
    public List<TestedGame> Tested { get; init; } = [];
    public List<InstallRule> Rules { get; init; } = [];
    public HashSet<string> Profiles { get; init; } = new(StringComparer.OrdinalIgnoreCase);

    static readonly JsonSerializerOptions Json = new() { PropertyNamingPolicy = JsonNamingPolicy.SnakeCaseLower, ReadCommentHandling = JsonCommentHandling.Skip };

    public static Catalog Load(string payloadRoot, string rulesJson)
    {
        var mod = Path.Combine(payloadRoot, "x64", "Gyro4All");
        var games = Path.Combine(mod, "readme", "docs", "GAMES.md");
        var profiles = Path.Combine(mod, "profiles");
        return new Catalog
        {
            Tested = File.Exists(games) ? ParseGames(File.ReadAllText(games)) : [],
            Rules = JsonSerializer.Deserialize<List<InstallRule>>(rulesJson, Json) ?? [],
            Profiles = new(Directory.Exists(profiles) ? Directory.EnumerateFiles(profiles, "*.ini").Select(f => Path.GetFileNameWithoutExtension(f)) : [],
                           StringComparer.OrdinalIgnoreCase),
        };
    }

    /// <summary>The rows whose status is a check mark or a warning sign (both work), markdown removed.</summary>
    public static List<TestedGame> ParseGames(string markdown)
    {
        var rows = new List<TestedGame>();
        foreach (var line in markdown.Split('\n'))
        {
            if (!line.StartsWith('|')) continue;
            var cells = line.Trim().Trim('|').Split('|');
            if (cells.Length < 5 || !(cells[1].Contains('✅') || cells[1].Contains('⚠'))) continue;
            List<string> exes = [], folders = [];
            foreach (Match code in CodeSpan().Matches(cells[4]))
            {
                // "Death Stranding" names two exes in two spans; patterns (*-Shipping.exe) and paths aren't exe names.
                var text = code.Groups[1].Value;
                if (text.EndsWith(".exe", StringComparison.OrdinalIgnoreCase))
                {
                    if (text.IndexOfAny(['\\', '/', '*', '<']) < 0) exes.Add(text);
                }
                else if (cells[4][..code.Index].TrimEnd().EndsWith(" in", StringComparison.OrdinalIgnoreCase) || text.Contains("Binaries\\"))
                    folders.Add(text.Trim('\\'));
            }
            rows.Add(new(Clean(cells[0]), Clean(cells[1]), Clean(cells[2]), Clean(cells[4]), exes, folders, cells[1].Trim(), cells[4].Trim()));
        }
        return rows;
    }

    static string Clean(string cell) =>
        Emoji().Replace(Link().Replace(cell, "$1"), "").Replace("`", "").Replace("**", "").Replace("*", "").Trim();

    /// <summary>
    /// A status or notes cell of GAMES.md as the window shows it, in the chosen language: sentence by sentence from notes.json,
    /// whose rows have the names in backticks as values ({0}). A sentence that isn't there shows in English.
    /// </summary>
    public static string Shown(string cell)
    {
        var shown = Sentences(cell).Select(s =>
        {
            var text = Texts.TrNote(s.Key);
            for (var i = 0; i < s.Values.Count; i++) text = text.Replace($"{{{i}}}", s.Values[i]);
            return text;
        });
        return string.Join(Texts.Language == "zh-CN" ? "" : " ", shown);
    }

    /// <summary>A cell's sentences as notes.json has them: links, emoji and emphasis removed, each name in backticks a value.</summary>
    public static IEnumerable<(string Key, List<string> Values)> Sentences(string cell)
    {
        var values = new List<string>();
        var text = CodeSpan().Replace(Emoji().Replace(Link().Replace(cell, "$1"), ""), code => { values.Add(code.Groups[1].Value); return "\u0001"; });
        var next = 0;
        foreach (var sentence in SentenceEnd().Split(text.Replace("*", "").Trim()).Where(s => s.Length > 0))
        {
            List<string> mine = [];
            var key = Regex.Replace(sentence, "\u0001", _ => { mine.Add(values[next++]); return $"{{{mine.Count - 1}}}"; });
            yield return (key, mine);
        }
    }

    /// <summary>The row of a game, by its store name; the edition in the row's brackets is optional.</summary>
    public TestedGame? FindByName(string name)
    {
        var wanted = Text.Plain(name);
        return Tested.FirstOrDefault(t => Text.Plain(t.Name) == wanted) ??
               Tested.FirstOrDefault(t => Text.Plain(Brackets().Replace(t.Name, "")) == wanted ||
                                          Text.Plain(t.Name.Replace("(", "").Replace(")", "")) == wanted);
    }

    /// <summary>The row that names this exe, unless several do (metro.exe).</summary>
    public TestedGame? FindByExe(string exe)
    {
        var rows = Tested.Where(t => t.Exes.Any(e => Text.Same(e, Path.GetFileName(exe)))).Take(2).ToList();
        return rows.Count == 1 ? rows[0] : null;
    }

    public InstallRule? RuleFor(string exe, string store) =>
        Rules.FirstOrDefault(r => Text.Same(r.Exe, Path.GetFileName(exe)) && !(r.ExceptStore.Length > 0 && Text.Same(r.ExceptStore, store)));

    public bool KnowsExe(string exe) =>
        Profiles.Contains(Path.GetFileNameWithoutExtension(exe)) || Tested.Any(t => t.Exes.Any(e => Text.Same(e, exe)));

    [GeneratedRegex("`([^`]+)`")] private static partial Regex CodeSpan();
    [GeneratedRegex(@"\[([^\]]*)\]\([^)]*\)")] private static partial Regex Link();
    [GeneratedRegex(@"[\u2600-\u27BF\uFE0F]")] private static partial Regex Emoji();
    [GeneratedRegex(@"\([^)]*\)")] private static partial Regex Brackets();
    [GeneratedRegex(@"(?<=\.)(?<!e\.g\.)\s+(?=[A-Z0-9\u0001])")] private static partial Regex SentenceEnd();
}
