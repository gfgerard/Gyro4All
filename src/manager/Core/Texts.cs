// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

using System.Globalization;
using System.Runtime.InteropServices;
using System.Text.Json;

namespace Gyro4AllManager.Core;

/// <summary>
/// The manager's texts in the languages of the in-game panel (src/panel/settings_text.hpp). The code and the markup have them in
/// English; texts.json has the others, by the English text ("{0}" for each value in it). A text that isn't there shows in English.
/// </summary>
public static class Texts
{
    public static readonly (string Code, string Name)[] Languages =
    [
        ("en", "English"), ("fr", "Français"), ("de", "Deutsch"), ("es", "Español"), ("it", "Italiano"), ("pt", "Português"),
        ("ru", "Русский"), ("zh-CN", "简体中文"),
    ];
    public static readonly Dictionary<string, Dictionary<string, string>> Table = Load("texts.json");
    /// <summary>GAMES.md's status and notes, by sentence (Catalog.Shown).</summary>
    public static readonly Dictionary<string, Dictionary<string, string>> Notes = Load("notes.json");

    /// <summary>A code of Languages.</summary>
    public static string Language { get; set; } = "en";

    static Dictionary<string, Dictionary<string, string>> Load(string name)
    {
        using var json = typeof(Texts).Assembly.GetManifestResourceStream(name)!;
        return JsonSerializer.Deserialize<Dictionary<string, Dictionary<string, string>>>(json)!;
    }

    public static string Tr(string english) => Table.TryGetValue(english, out var row) && row.TryGetValue(Language, out var text) ? text : english;

    public static string TrNote(string english) => Notes.TryGetValue(english, out var row) && row.TryGetValue(Language, out var text) ? text : english;

    /// <summary>For a text with values in it: TrF($"Next to {exe}").</summary>
    public static string TrF(FormattableString english) => string.Format(CultureInfo.InvariantCulture, Tr(english.Format), english.GetArguments());

    /// <summary>The saved language, else that of Windows, else English.</summary>
    public static string Choose(string saved) => Languages.Any(l => l.Code == saved) ? saved : FromWindows(GetUserDefaultUILanguage());

    /// <summary>As windows_language() in src/core/host.cpp. Not from .NET's cultures: the manager runs without them (InvariantGlobalization).</summary>
    public static string FromWindows(ushort language) => (language & 0x3FF) switch
    {
        0x0C => "fr", 0x07 => "de", 0x0A => "es", 0x10 => "it", 0x16 => "pt", 0x19 => "ru",
        0x04 when language >> 10 is 0 or 2 or 4 => "zh-CN",  // simplified: neutral, China and Singapore
        _ => "en",
    };

    [DllImport("kernel32.dll")] static extern ushort GetUserDefaultUILanguage();
}
