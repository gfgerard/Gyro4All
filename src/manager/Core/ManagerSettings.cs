// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

using System.Text.Json;
using System.Text.Json.Serialization;

namespace Gyro4AllManager.Core;

/// <summary>
/// The manager's own files: settings.json, the user's presets, reports and the log. In %LOCALAPPDATA%\Gyro4AllManager, not
/// beside the exe, so a newly extracted copy finds them. GYRO4ALL_MANAGER_DATA: another folder (tests, a portable copy).
/// </summary>
public static class DataDir
{
    public static string Root { get; } =
        Environment.GetEnvironmentVariable("GYRO4ALL_MANAGER_DATA") is { Length: > 0 } dir ? Path.GetFullPath(dir)
        : Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Gyro4AllManager");
    public static string Reports => Path.Combine(Root, "reports");
}

public sealed class ManagerSettings
{
    public List<string> ScanFolders { get; set; } = [];
    public List<string> AddedExes { get; set; } = [];
    public Dictionary<string, string> ChosenExes { get; set; } = new(StringComparer.OrdinalIgnoreCase);  // install folder -> exe
    public HashSet<string> Hidden { get; set; } = new(StringComparer.OrdinalIgnoreCase);                  // install folders
    public List<Preset> Presets { get; set; } = [];
    public Dictionary<string, string> PresetOf { get; set; } = new(StringComparer.OrdinalIgnoreCase);     // install folder -> its preset's folder
    public string LastPreset { get; set; } = "";  // the folder of the last one used: a new install offers it
    // Managers before the presets had one set of "default settings", from this game: Presets.ImportDefaults.
    [JsonIgnore(Condition = JsonIgnoreCondition.WhenWritingNull)] public string? DefaultsFrom { get; set; }
    public bool DefaultsImported { get; set; }
    public HashSet<string> SeenNotices { get; set; } = [];
    public string Language { get; set; } = "";  // a code of Texts.Languages; "" = Windows' language

    static string PathOf(string root) => Path.Combine(root, "settings.json");
    static readonly JsonSerializerOptions Json = new() { WriteIndented = true };

    public static ManagerSettings Load(string root)
    {
        var file = PathOf(root);
        if (!File.Exists(file)) return new();
        try
        {
            var read = JsonSerializer.Deserialize<ManagerSettings>(File.ReadAllText(file)) ?? new();
            // The serializer makes its own collections, which compare case-sensitively.
            read.ChosenExes = new(read.ChosenExes ?? [], StringComparer.OrdinalIgnoreCase);
            read.Hidden = new(read.Hidden ?? [], StringComparer.OrdinalIgnoreCase);
            read.ScanFolders ??= [];
            read.AddedExes ??= [];
            read.SeenNotices ??= [];
            read.Presets = [.. (read.Presets ?? []).Where(p => p is not null && Core.Presets.IsFolder(p.Folder) && Core.Presets.Clean(p.Name).Length > 0)];
            read.PresetOf = new(read.PresetOf ?? [], StringComparer.OrdinalIgnoreCase);
            read.LastPreset ??= "";
            read.Language ??= "";
            return read;
        }
        catch (Exception e) when (e is JsonException or IOException or UnauthorizedAccessException)
        {
            Log.Write($"settings.json not read, kept as settings.bad.json: {e.Message}");
            try { File.Copy(file, Path.Combine(root, "settings.bad.json"), true); } catch (IOException) { }
            return new();
        }
    }

    public void Save(string root)
    {
        Directory.CreateDirectory(root);
        var temp = PathOf(root) + ".new";
        File.WriteAllText(temp, JsonSerializer.Serialize(this, Json));
        File.Move(temp, PathOf(root), true);
    }
}

public static class Log
{
    static readonly Lock Gate = new();

    public static void Write(string line)
    {
        lock (Gate)
            try
            {
                Directory.CreateDirectory(DataDir.Root);
                var file = Path.Combine(DataDir.Root, "manager.log");
                if (File.Exists(file) && new FileInfo(file).Length > 1 << 20) File.Delete(file);
                File.AppendAllText(file, $"[{DateTime.Now:yyyy-MM-dd HH:mm:ss}] {line}{Environment.NewLine}");
            }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }  // a log that can't be written stops nothing
    }
}
