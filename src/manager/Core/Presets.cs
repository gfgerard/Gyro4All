// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

using static Gyro4AllManager.Core.Texts;

namespace Gyro4AllManager.Core;

/// <summary>A copy of one game's settings with the user's name for it. Its files are in presets\Folder: renaming moves nothing.</summary>
public sealed class Preset
{
    public string Name { get; set; } = "";
    public string Folder { get; set; } = "";
}

/// <summary>
/// The user's presets: the names in settings.json, the files in the manager's folder. The games get copies, so changing or deleting a
/// preset doesn't touch them. Every change is written at once; one that can't be written leaves the list as it was.
/// </summary>
public static class Presets
{
    public const int MaxName = 40;

    public static string DirOf(string root, Preset preset) => Path.Combine(root, "presets", preset.Folder);

    /// <summary>Its files are there: they can be deleted by hand.</summary>
    public static bool Usable(string root, Preset preset) => Installer.HasSettings(DirOf(root, preset));

    /// <summary>The name as it is kept: no spaces at the ends, one between words, at most <see cref="MaxName"/> characters.</summary>
    public static string Clean(string? name)
    {
        var clean = string.Join(' ', (name ?? "").Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries));
        return clean.Length > MaxName ? clean[..MaxName].TrimEnd() : clean;
    }

    public static Preset? Find(ManagerSettings settings, string name) => settings.Presets.FirstOrDefault(p => Text.Same(p.Name, Clean(name)));

    /// <summary>Why these can't be the names of the presets, "" if they can.</summary>
    public static string Problem(IEnumerable<string> names)
    {
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (var name in names.Select(Clean))
        {
            if (name.Length == 0) return Tr("Write a name.");
            if (!seen.Add(name)) return TrF($"There is already a preset called {name}.");
        }
        return "";
    }

    /// <summary>Saves the game's settings under this name: a new preset, or the one that has the name.</summary>
    public static Preset Save(ManagerSettings settings, string root, Game game, string name)
    {
        if (Problem([name]) is { Length: > 0 } problem) throw new UserError(problem);
        var known = Find(settings, name);
        var preset = known ?? new() { Name = Clean(name), Folder = NewFolder() };
        Installer.SaveSettings(game, DirOf(root, preset));
        Change(settings, root, () =>
        {
            if (known is null) settings.Presets.Add(preset);
            settings.LastPreset = settings.PresetOf[game.InstallDir] = preset.Folder;
        });
        return preset;
    }

    /// <summary>The presets that stay, with their names; the others are deleted.</summary>
    public static void Update(ManagerSettings settings, string root, IReadOnlyList<(Preset Preset, string Name)> kept)
    {
        if (Problem(kept.Select(k => k.Name)) is { Length: > 0 } problem) throw new UserError(problem);
        var gone = settings.Presets.Where(p => kept.All(k => k.Preset != p)).ToList();
        Change(settings, root, () =>
        {
            settings.Presets = [.. kept.Select(k => new Preset { Name = Clean(k.Name), Folder = k.Preset.Folder })];
            if (settings.Presets.All(p => p.Folder != settings.LastPreset)) settings.LastPreset = "";
            foreach (var dir in settings.PresetOf.Where(p => settings.Presets.All(k => k.Folder != p.Value)).Select(p => p.Key).ToList()) settings.PresetOf.Remove(dir);
        });
        // Out of the list first: a folder that can't be deleted now only takes a little room.
        foreach (var preset in gone)
        {
            try { if (Directory.Exists(DirOf(root, preset))) Directory.Delete(DirOf(root, preset), true); }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { Log.Write($"preset {preset.Folder} not deleted: {e.Message}"); }
        }
    }

    /// <summary>The game has the preset's settings now. The next install offers the same one.</summary>
    public static void Used(ManagerSettings settings, string root, Game game, Preset preset) =>
        Change(settings, root, () => settings.LastPreset = settings.PresetOf[game.InstallDir] = preset.Folder);

    /// <summary>The game's settings no longer come from a preset.</summary>
    public static void Forget(ManagerSettings settings, string root, Game game)
    {
        if (settings.PresetOf.ContainsKey(game.InstallDir)) Change(settings, root, () => settings.PresetOf.Remove(game.InstallDir));
    }

    /// <summary>The preset the game's settings came from, null if none, and whether they are still the same.</summary>
    public static (Preset? Preset, bool Same) Of(ManagerSettings settings, string root, Game game)
    {
        var preset = settings.PresetOf.TryGetValue(game.InstallDir, out var folder) ? settings.Presets.FirstOrDefault(p => p.Folder == folder) : null;
        if (preset is null || !Installer.HasSettings(Installer.ModDir(game))) return (null, false);
        return (preset, Installer.SameSettings(DirOf(root, preset), Installer.ModDir(game)));
    }

    /// <summary>Once: the single "default settings" of managers before the presets become one. Their folder stays.</summary>
    public static void ImportDefaults(ManagerSettings settings, string root)
    {
        if (settings.DefaultsImported) return;
        var defaults = Path.Combine(root, "defaults");
        Preset? preset = null;
        if (Installer.HasSettings(defaults))
        {
            var name = Clean(settings.DefaultsFrom);
            preset = new() { Name = name.Length > 0 && Find(settings, name) is null ? name : Tr("My settings"), Folder = NewFolder() };
            Directory.CreateDirectory(DirOf(root, preset));
            foreach (var file in Directory.EnumerateFiles(defaults, "*.ini")) File.Copy(file, Path.Combine(DirOf(root, preset), Path.GetFileName(file)));
        }
        Change(settings, root, () =>
        {
            if (preset is not null && Find(settings, preset.Name) is null)
            {
                settings.Presets.Add(preset);
                settings.LastPreset = preset.Folder;
            }
            (settings.DefaultsFrom, settings.DefaultsImported) = (null, true);
        });
    }

    static string NewFolder() => Guid.NewGuid().ToString("N")[..12];

    /// <summary>A folder's name as NewFolder makes it: settings.json can be edited, and its folders are deleted with the preset.</summary>
    public static bool IsFolder(string? folder) => folder is { Length: 12 } && folder.All(char.IsAsciiHexDigitLower);

    static void Change(ManagerSettings settings, string root, Action change)
    {
        var (presets, games, last, from, imported) = (settings.Presets.ToList(), new Dictionary<string, string>(settings.PresetOf, settings.PresetOf.Comparer), settings.LastPreset, settings.DefaultsFrom, settings.DefaultsImported);
        change();
        try { settings.Save(root); }
        catch
        {
            (settings.Presets, settings.PresetOf, settings.LastPreset, settings.DefaultsFrom, settings.DefaultsImported) = (presets, games, last, from, imported);
            throw;
        }
    }
}
