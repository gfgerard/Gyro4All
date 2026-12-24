// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

using System.IO.Compression;
using System.Text.RegularExpressions;
using static Gyro4AllManager.Core.Texts;

namespace Gyro4AllManager.Core;

/// <summary>A game's settings, logs and profile in a zip, and the prefilled issue form. The user sends them; we don't.</summary>
public static partial class Report
{
    static readonly string[] Extensions = [".ini", ".log", ".csv", ".txt"];
    static string UserProfile => Environment.GetFolderPath(Environment.SpecialFolder.UserProfile);

    public static string Make(Game game, string reportsDir)
    {
        var dir = Installer.ModDir(game);
        if (!File.Exists(Path.Combine(dir, "Gyro4All.log")))
            throw new UserError(Tr("There is no Gyro4All.log for this game yet. Install Gyro4All, play for a minute (turn the camera with the stick and with the gyro), quit, then report."));
        Directory.CreateDirectory(reportsDir);
        var path = Path.Combine(reportsDir, game.ExeStem + "-report.zip");
        using var zip = new ZipArchive(File.Create(path), ZipArchiveMode.Create);
        foreach (var file in Directory.EnumerateFiles(dir).Where(f => Extensions.Contains(Path.GetExtension(f).ToLowerInvariant())))
            AddScrubbed(file, Path.GetFileName(file));
        // The game's own profile and what the probe suggested for it (<stem>.ini, <stem>.suggested.ini).
        var profiles = Path.Combine(dir, "profiles");
        if (Directory.Exists(profiles))
            foreach (var file in Directory.EnumerateFiles(profiles).Where(f => Path.GetFileName(f).StartsWith(game.ExeStem + ".", StringComparison.OrdinalIgnoreCase)))
                AddScrubbed(file, "profiles/" + Path.GetFileName(file));
        return path;

        void AddScrubbed(string file, string name)
        {
            using var writer = new StreamWriter(zip.CreateEntry(name).Open());
            writer.Write(Scrub(ReadShared(file), UserProfile));
        }
    }

    // The game may be running, with its log open.
    static StreamReader OpenShared(string file) => new(new FileStream(file, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete));

    static string ReadShared(string file)
    {
        using var reader = OpenShared(file);
        return reader.ReadToEnd();
    }

    /// <summary>The text with the user's Windows folder, and the Linux one seen from Wine, whose names are often the person's, replaced.</summary>
    public static string Scrub(string text, string userProfile) => LinuxHome().Replace(
        userProfile.Length == 0 ? text
        : text.Replace(userProfile, "%USERPROFILE%", StringComparison.OrdinalIgnoreCase)
              .Replace(userProfile.Replace('\\', '/'), "%USERPROFILE%", StringComparison.OrdinalIgnoreCase), "$1%USER%");

    // Z:\home\someone, /home/someone (/var/home in Fedora Atomic and Bazzite) and a disk's /run/media/someone or /media/someone.
    [GeneratedRegex(@"((?:\bZ:[\\/]+|(?<![\w.:\\/])/)(?:(?:var[\\/]+)?home|(?:run[\\/]+)?media)[\\/]+)[^\\/\s""]+", RegexOptions.IgnoreCase)] private static partial Regex LinuxHome();

    /// <summary>The last `what` of the game's log to the end of its line ("engine: ", "camera: ").</summary>
    public static string LastLogLine(Game game, string what)
    {
        var last = "";
        var log = Path.Combine(Installer.ModDir(game), "Gyro4All.log");
        if (!File.Exists(log)) return last;
        try
        {
            using var reader = OpenShared(log);
            while (reader.ReadLine() is { } line)
                if (line.LastIndexOf(what, StringComparison.Ordinal) is var at and >= 0) last = line[at..];
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { }
        return last;
    }

    /// <summary>The project's bug report form, its sections filled in with what the manager knows.</summary>
    public static string BugUrl(Game game)
    {
        string Line(string what) => Scrub(LastLogLine(game, what), UserProfile) is { Length: > 0 } line ? line[..Math.Min(line.Length, 300)] : "(not in the log)";
        return Form("bug_report.md", game.Name + ": ", $"""
            **Describe the bug:**


            **To Reproduce:**


            **Desktop (please complete the following information):**

             - OS: {(Wine.Running ? $"Linux, Wine {Wine.Version}" : $"Windows {Environment.OSVersion.Version}")}
             - Controller used, and its connection (USB / Bluetooth, Steam Input on or off):

            **Additional context:**

            {About(game)}
             - Gyro4All: {(game.Installed ? $"{game.InstalledVersion} as {game.InstalledAs}" : "not installed")}
             - {Line("engine: ")}
             - {Line("camera: ")}

            > [!IMPORTANT]
            > **Attach the report zip made by Gyro4All Manager: drag it into this box.**
            """);
    }

    /// <summary>The project's form to ask for a new game.</summary>
    public static string SupportUrl(Game game) => Form("game_support.md", "Support for game: " + game.Name, About(game));

    static string About(Game game) => $" - Game: {game.Name} ({game.Store})\n - Exe: {Path.GetFileName(game.Exe)} ({(game.X86 ? "32" : "64")}-bit)";

    static string Form(string template, string title, string body) =>
        $"{Online.IssuesUrl}?template={template}&title={Uri.EscapeDataString(title)}&body={Uri.EscapeDataString(body)}";
}
