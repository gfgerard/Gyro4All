// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

using System.Globalization;
using System.Text;
using static Gyro4AllManager.Core.Texts;

namespace Gyro4AllManager.Core;

public enum SettingKind { Check, Number, Choice, Button, Buttons, Degrees }

/// <summary>
/// One setting of the game panel's "Gyro4All settings" window (src/panel/settings_ui.cpp: same keys, limits and defaults;
/// a unit test compares the keys). Section starts a new block. ShownWhen: the key and a test of its value.
/// </summary>
public sealed record Setting(string Key, SettingKind Kind, string Label, string Help, string Default = "")
{
    public string Section { get; init; } = "";
    public bool Restart { get; init; }  // its help ends with GameSettings.RestartHelp
    public double Min { get; init; }
    public double Max { get; init; } = 1;
    public double Step { get; init; } = 1;
    public (string Value, string Label)[] Choices { get; init; } = [];
    public (string Key, Func<string, bool> Test)? ShownWhen { get; init; }

    /// <summary>What is wrong with a typed value, "" if nothing.</summary>
    public string Problem(string value)
    {
        var parts = value.Split(',', StringSplitOptions.TrimEntries | StringSplitOptions.RemoveEmptyEntries);
        if (Kind == SettingKind.Buttons && parts.FirstOrDefault(p => PadButtons.Index(p) < 0) is { } unknown)
            return TrF($"{Tr(Label)}: \"{unknown}\" isn't a button name. Use names like LT, RB, Y or Triangle, separated by commas.");
        if (Kind == SettingKind.Degrees && parts.FirstOrDefault(p => !double.TryParse(p, NumberStyles.Float, CultureInfo.InvariantCulture, out var d) || d is < 1 or >= 180) is { } wrong)
            return TrF($"{Tr(Label)}: \"{wrong}\" isn't a number of degrees between 1 and 179.");
        return "";
    }
}

/// <summary>The button names Gyro4All.ini takes (parse_button in src/core/host.cpp), Xbox's first, then PlayStation's.</summary>
public static class PadButtons
{
    public static readonly string[][] Names =
    [
        ["LT", "L2"], ["RT", "R2"], ["LB", "L1"], ["RB", "R1"], ["LS", "L3"], ["RS", "R3"], ["A", "Cross"], ["B", "Circle"],
        ["X", "Square"], ["Y", "Triangle"], ["Back", "Create", "View"], ["Start", "Options", "Menu"], ["Up"], ["Down"], ["Left"], ["Right"],
        ["Touchpad"], ["Misc", "Misc1"], ["LP1"], ["RP1"], ["LP2"], ["RP2"],
    ];

    public static int Index(string name) => Array.FindIndex(Names, n => n.Contains(name.Trim(), StringComparer.OrdinalIgnoreCase));
    static string[] Split(string list) => list.Split(',', StringSplitOptions.TrimEntries | StringSplitOptions.RemoveEmptyEntries);
    public static bool Has(string list, int button) => Split(list).Any(n => Index(n) == button);
    /// <summary>The comma-separated list without the button, by any of its names, or with it at the end.</summary>
    public static string Toggle(string list, int button) =>
        string.Join(",", Has(list, button) ? Split(list).Where(n => Index(n) != button) : Split(list).Append(Names[button][0]));
    public static bool IsTrigger(string name) => Index(name) is 0 or 1;
}

/// <summary>A game's Gyro4All.ini and the menu key of its gyrolib.ini.</summary>
public static class GameSettings
{
    static readonly Func<string, bool> On = v => v.Length > 0 && v != "0", Set = v => v.Length > 0;
    static readonly (string, string)[] Modes = [("", "(needs a button)"), ("Hold", "Hold"), ("Toggle", "Toggle")];
    public const string RestartHelp = "Restart the game to apply.";
    const string ProfileHelp = "Extra sensitivity tab in the in-game panel. It needs both its button and its mode.";

    public static readonly Setting[] All =
    [
        new("GyroOffButtons", SettingKind.Buttons, "Buttons", "Held for the time below, they stop the gyro until released (a weapon wheel). Separated by commas, e.g. Triangle or RB,LB.") { Section = "Gyro off while held" },
        Number("GyroOffHoldMs", "Hold time (ms)", "How long a button must be held before the gyro stops. 0 = at once.", 0, 2000, 200, 50),

        new("XInput", SettingKind.Choice, "XInput controller emulation", "Show a non-Xbox controller to the game as an Xbox one. Auto: only when the game doesn't read the controller itself.", "1")
            { Restart = true, Section = "Controller emulation", Choices = [("0", "Off"), ("1", "Auto"), ("2", "Always")] },
        Check("XInputNintendoLabels", "Swap A/B and X/Y (Nintendo layout)", "Face buttons by label, not by position.") with { Restart = true },
        Check("XInputTouchpadBack", "Touchpad click also presses View (Back)", "The DualSense touchpad click acts as the Create / View button.", "1") with { Restart = true },
        Check("DualSenseAsDualShock4", "Show the DualSense to the game as a DualShock 4", "For games that support the DualShock 4 but not the DualSense.") with { Restart = true },

        Check("NativeFlickStick", "Flick stick with the game's own PlayStation support", "Flick stick also in games that read the PlayStation controller themselves, keeping their PlayStation icons.") with { Section = "Flick stick" },

        Check("StickCamera", "The right stick turns the camera through Gyro4All", "For games whose right-stick turn is too slow even at full deflection.") with { Restart = true, Section = "Stick camera" },
        Stick(Number("StickSpeed", "Speed, sideways (degrees/s)", "", 60, 1080, 360, 10)),
        Stick(Number("StickSpeedPitch", "Speed, up and down (degrees/s)", "", 60, 1080, 200, 10)),
        Stick(Number("StickDeadzone", "Deadzone (%)", "", 0, 50, 10)),
        Stick(Number("StickCurve", "Response curve", "1 = linear, higher = finer near the centre.", 1, 4, 2, 0.1)),
        Stick(Number("StickEdge", "Edge (%)", "Past this deflection the speed goes up to the edge speed.", 0, 100, 90)),
        Stick(Number("StickEdgeSpeed", "Edge speed (degrees/s)", "", 60, 1080, 720, 10)),
        Stick(Number("StickEdgeRamp", "Edge ramp (ms)", "How long the speed takes to reach the edge speed.", 0, 2000, 400, 50)),
        Stick(Check("StickInvertY", "Invert up and down", "")),
        Stick(new("StickCameraPassButtons", SettingKind.Buttons, "Pass buttons", "Held, they give the right stick back to the game (weapon wheels). Separated by commas, e.g. RB,LB.")),

        Check("StickFallback", "Stick fallback", "When the game undoes Gyro4All's camera turns, or its camera wasn't found, the gyro goes to the game as right-stick input.", "1") with { Restart = true, Section = "Stick fallback" },

        Number("ZoomReferenceFOV", "Unzoomed FOV (horizontal degrees)", "The game's field of view when not aiming. 0 = the game's own value where Gyro4All reads it, else 90.", 0, 150, 0) with { Section = "Zoom compensation (needs \"Adapt to Zoom\" on in the in-game panel)" },
        Number("ZoomStrength", "Strength (%)", "100 = a zoom moves the view on screen as fast as unzoomed play. Lower keeps zoomed views faster. 0 = no effect.", 0, 200, 100, 5),
        new("ZoomSource", SettingKind.Choice, "FOV source", "Manual: for games whose field of view Gyro4All can't read, or that doesn't follow their scopes.")
            { Choices = [("", "Auto (the game's FOV)"), ("Manual", "Manual (levels for aim buttons below)")] },
        new("ZoomAimButton", SettingKind.Button, "Aim button", "Manual zoom: selects the first zoom level."),
        new("ZoomAimMode", SettingKind.Choice, "Aim mode", "") { Choices = Modes, ShownWhen = ("ZoomAimButton", Set) },
        Zoom(new("ZoomCycleButton", SettingKind.Button, "Next zoom level", "While aiming, each press goes to the next level, and back to the first after the last.")),
        Zoom(new("ZoomLevelsFOV", SettingKind.Degrees, "Zoom levels (horizontal degrees)", "The field of view of each level, the aim first. Separated by commas, e.g. 55,30,15.")),
        Zoom(Check("ZoomRememberLevel", "Remember the last zoom level", "The next aim starts at the level used last.")),
        Zoom(new("ZoomResetButtons", SettingKind.Buttons, "Reset buttons", "Usually the weapon switch: back to the first level. Separated by commas, e.g. Y.")),
        Zoom(Number("ZoomRampMs", "Ramp (ms)", "The gyro eases to each level's speed over this time.", 0, 1000, 150, 10)),

        .. Profile("AdsProfile", "ADS (aiming down sights)", ProfileHelp, "Sensitivity profiles (other gyro settings while aiming)"),
        .. Profile("AltAdsProfile", "ALT_ADS (second aim)", ProfileHelp),
        .. Profile("OtherProfile", "OTHER", ProfileHelp),

        Check("SensorPacing", "Play each frame's own sensor time", "An even turn at a steady hand.", "1") with { Section = "Sensor pacing" },
        Number("SensorPacingDelayUs", "Pacing delay (microseconds)", "How far behind the frame the motion is played. -1 = automatic, 0 = none.", -1, 5000, -1, 100) with { ShownWhen = ("SensorPacing", On) },

        Check("Notices", "On-screen notices", "Off: they go to the log only.", "1") with { Restart = true, Section = "Notices" },
    ];

    static Setting Check(string key, string label, string help, string fallback = "0") => new(key, SettingKind.Check, label, help, fallback);
    static Setting Number(string key, string label, string help, double min, double max, double fallback, double step = 1) =>
        new(key, SettingKind.Number, label, help, NumberText(fallback)) { Min = min, Max = max, Step = step };
    static Setting Stick(Setting setting) => setting with { ShownWhen = ("StickCamera", On) };
    static Setting Zoom(Setting setting) => setting with { ShownWhen = ("ZoomAimButton", Set) };
    static Setting[] Profile(string prefix, string label, string help, string section = "") =>
    [
        new(prefix + "Button", SettingKind.Button, label, help) { Section = section },
        new(prefix + "Mode", SettingKind.Choice, "Mode", "") { Choices = Modes, ShownWhen = (prefix + "Button", Set) },
        Number(prefix + "TriggerThreshold", "Trigger threshold (%)", "How far the trigger must be pulled. 100 = only a full pull.", 1, 100, 24.4) with { ShownWhen = (prefix + "Button", PadButtons.IsTrigger) },
    ];

    public static string NumberText(double value) => Math.Round(value, 2).ToString(CultureInfo.InvariantCulture);

    static string ModIni(Game game) => Path.Combine(Installer.ModDir(game), "Gyro4All.ini");
    static string GyroLibIni(Game game) => Path.Combine(Installer.ModDir(game), "gyrolib.ini");
    static string ProfileIni(Game game) => Path.Combine(Installer.ModDir(game), "profiles", game.ExeStem + ".ini");

    /// <summary>Each setting's value in the game, and whether the game's profile sets it: there it wins over Gyro4All.ini.</summary>
    public static Dictionary<string, (string Value, bool FromProfile)> Load(Game game)
    {
        var (ini, profile) = (ReadText(ModIni(game)), ReadText(ProfileIni(game)));
        return All.ToDictionary(s => s.Key, s => IniText.Get(profile, s.Key, IniText.Sections) is { Length: > 0 } value ? (value, true)
                                                 : (IniText.Get(ini, s.Key, IniText.Sections) is { Length: > 0 } own ? own : s.Default, false));
    }

    public static bool HasModIni(Game game) => File.Exists(ModIni(game));

    /// <summary>Writes the changed keys into Gyro4All.ini; the rest of the file, comments too, stays.</summary>
    public static void Save(Game game, IReadOnlyDictionary<string, string> changes) => Installer.Guard(game, () =>
        Replace(ModIni(game), changes.Aggregate(ReadText(ModIni(game)), (text, c) => IniText.Set(text, c.Key, c.Value, IniText.Sections[0]))));

    const string MenuKeyName = "ui.menu_key";

    /// <summary>The key that opens the panel in the game (F1 to F24), "" = none. GyroLib's default is F10.</summary>
    public static string MenuKey(Game game) => IniText.Get(ReadText(GyroLibIni(game)), MenuKeyName)?.ToUpperInvariant() ?? "F10";

    /// <summary>The panel can be opened with the controller too (Start + Select).</summary>
    public static bool MenuOnPad(Game game) => IniText.Get(ReadText(GyroLibIni(game)), "ui.gamepad_menu_shortcut") != "0";

    /// <summary>GyroLib writes gyrolib.ini, with its format's version, on the game's first start: only then can it be edited.</summary>
    public static bool HasMenuKey(Game game) => File.Exists(GyroLibIni(game));

    public static void SetMenuKey(Game game, string key) => Installer.Guard(game, () => Replace(GyroLibIni(game), IniText.Set(ReadText(GyroLibIni(game)), MenuKeyName, key)));

    // Latin-1 both ways: the bytes we don't change stay as they were.
    static string ReadText(string file)
    {
        try { return File.Exists(file) ? File.ReadAllText(file, Encoding.Latin1) : ""; }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { return ""; }
    }

    // Swapped in whole: a running game, which watches both files, never reads half of one.
    static void Replace(string file, string text)
    {
        if (!File.Exists(file)) throw new FileNotFoundException(TrF($"{file} is gone."));
        File.WriteAllText(file + ".tmp", text, Encoding.Latin1);
        File.Move(file + ".tmp", file, true);
    }
}

/// <summary>Reads and changes one key of an INI text, as Windows and src/core/settings.cpp do.</summary>
public static class IniText
{
    public static readonly string[] Sections = ["Gyro4All", "GyroUE"];  // the second: files from before the rename

    /// <summary>The key's value in the first of the sections that has one (none given: a file without sections).</summary>
    public static string? Get(string text, string key, params string[] sections)
    {
        foreach (var section in sections.DefaultIfEmpty(""))
        {
            var current = "";
            foreach (var line in text.Split('\n').Select(l => l.Trim()))
                if (line.StartsWith('[')) current = line.Trim('[', ']', ' ');
                else if (Text.Same(current, section) && KeyOf(line) is { } name && Text.Same(name, key) && (line[(line.IndexOf('=') + 1)..].Trim() is var value) && (value.Length > 0 || section.Length == 0))
                    return value;
        }
        return null;
    }

    /// <summary>
    /// The text with the key set: in its own line, else in the commented-out default that documents it (";Key=default"),
    /// else in a new line at the end of the section.
    /// </summary>
    public static string Set(string text, string key, string value, string section = "")
    {
        var eol = text.Contains("\r\n") || text.Length == 0 ? "\r\n" : "\n";
        var lines = text.Replace("\r\n", "\n").TrimEnd('\n').Split('\n').ToList();
        if (text.Length == 0) lines.Clear();
        var (start, end) = (0, lines.Count);
        if (section.Length > 0)
        {
            start = lines.FindIndex(l => Text.Same(l.Trim(), $"[{section}]")) + 1;
            if (start == 0)
            {
                lines.Add($"[{section}]");
                start = end = lines.Count;
            }
            else if (lines.FindIndex(start, l => l.TrimStart().StartsWith('[')) is var next and >= 0) end = next;
        }
        var at = lines.FindIndex(start, end - start, l => Text.Same(KeyOf(l.Trim()) ?? "", key));
        if (at < 0) at = lines.FindIndex(start, end - start, l => l.StartsWith($";{key}=", StringComparison.OrdinalIgnoreCase));  // ";     Key=..." is an example in a comment
        if (at >= 0) lines[at] = $"{key}={value}";
        else
        {
            while (end > start && lines[end - 1].Trim().Length == 0) --end;
            lines.Insert(end, $"{key}={value}");
        }
        return string.Join(eol, lines) + eol;
    }

    static string? KeyOf(string line) => line.StartsWith(';') || line.StartsWith('#') || line.IndexOf('=') is not (var at and > 0) ? null : line[..at].Trim();
}
