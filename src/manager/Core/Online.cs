// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

using System.IO.Compression;
using System.Security.Cryptography;
using System.Text.Json;
using static Gyro4AllManager.Core.Texts;

namespace Gyro4AllManager.Core;

/// <summary>One entry of src/manager/online-notices.json. Until, MinVersion and MaxVersion limit who sees it.</summary>
public sealed record Notice
{
    public required string Id { get; init; }
    public required string Title { get; init; }
    public string Text { get; init; } = "";
    public string Url { get; init; } = "";
    /// <summary>Url when it is a whole https address, else null: the notice shows without its link.</summary>
    public Uri? Link => Uri.TryCreate(Url, UriKind.Absolute, out var link) && link.Scheme == Uri.UriSchemeHttps ? link : null;
    public DateOnly? Date { get; init; }
    public DateOnly? Until { get; init; }
    public Version? MinVersion { get; init; }
    public Version? MaxVersion { get; init; }
    /// <summary>By Texts.Languages' code. What a language doesn't have shows in English.</summary>
    public Dictionary<string, NoticeText?>? Translations { get; init; }
    public Notice In(string language) => Translations?.GetValueOrDefault(language) is { } own ? this with { Title = own.Title ?? Title, Text = own.Text ?? Text } : this;
}

public sealed record NoticeText(string? Title = null, string? Text = null);

public sealed record Update(Version Version, string Url, long Size, string Sha256, string Page);

/// <summary>The project's notices and new versions, read from its GitHub repository. Nothing is sent.</summary>
public sealed class Online(HttpClient http, string dataDir)
{
    const string Repo = "gfgerard/Gyro4All";
    const string NoticesUrl = $"https://raw.githubusercontent.com/{Repo}/main/src/manager/online-notices.json";
    const string LatestUrl = $"https://api.github.com/repos/{Repo}/releases/latest";
    public const string ProjectUrl = $"https://github.com/{Repo}";
    public const string IssuesUrl = ProjectUrl + "/issues/new";
    public const string ManagerUrl = $"https://github.com/{Repo}/releases/latest";
    public const string RuntimeUrl = "https://learn.microsoft.com/cpp/windows/latest-supported-vc-redist";
    public const string AsiLoaderUrl = "https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases/latest";
    static readonly JsonSerializerOptions Json = new() { PropertyNamingPolicy = JsonNamingPolicy.SnakeCaseLower, ReadCommentHandling = JsonCommentHandling.Skip, AllowTrailingCommas = true };

    /// <summary>The notices for this version and day, newest first; the last downloaded ones when offline.</summary>
    public async Task<List<Notice>> NoticesAsync(Version current)
    {
        var cache = Path.Combine(dataDir, "notices.json");
        var today = DateOnly.FromDateTime(DateTime.Now);
        try
        {
            var text = await http.GetStringAsync(NoticesUrl);
            var notices = ParseNotices(text, current, today);
            Directory.CreateDirectory(dataDir);
            await File.WriteAllTextAsync(cache, text);
            return notices;
        }
        catch (Exception e) when (e is HttpRequestException or TaskCanceledException or JsonException or IOException or UnauthorizedAccessException)
        {
            Log.Write($"notices: {e.Message}");
        }
        try { return File.Exists(cache) ? ParseNotices(await File.ReadAllTextAsync(cache), current, today) : []; }
        catch (Exception e) when (e is JsonException or IOException or UnauthorizedAccessException) { return []; }
    }

    public static List<Notice> ParseNotices(string json, Version current, DateOnly today) =>
        // The parser lets an explicit null through: that entry is left out, the others stay.
        [.. (JsonSerializer.Deserialize<List<Notice?>>(json, Json) ?? [])
            .OfType<Notice>().Where(n => n is { Id: not null, Title: not null, Text: not null, Url: not null })
            .Where(n => (n.Until is null || today <= n.Until) && (n.MinVersion is null || current >= n.MinVersion) && (n.MaxVersion is null || current <= n.MaxVersion))
            .OrderByDescending(n => n.Date)];

    /// <summary>The latest release when it is newer and has a manager zip. Throws when GitHub can't be read.</summary>
    public async Task<Update?> LatestAsync(Version current) => ParseRelease(await http.GetStringAsync(LatestUrl), current);

    public static Update? ParseRelease(string json, Version current)
    {
        using var release = JsonDocument.Parse(json);
        var root = release.RootElement;
        if (!Version.TryParse(root.GetProperty("tag_name").GetString()?.TrimStart('v'), out var version) || version <= current) return null;
        foreach (var asset in root.GetProperty("assets").EnumerateArray())
        {
            if (asset.GetProperty("name").GetString() != $"Gyro4All-v{version}-manager.zip") continue;
            // GitHub's own hash of the file: without it the download couldn't be checked, so there is no update to offer.
            var digest = asset.TryGetProperty("digest", out var d) ? d.GetString() ?? "" : "";
            var url = asset.GetProperty("browser_download_url").GetString() ?? "";
            if (!digest.StartsWith("sha256:") || !url.StartsWith(ProjectUrl + "/")) return null;
            return new(version, url, asset.GetProperty("size").GetInt64(), digest[7..], root.GetProperty("html_url").GetString() ?? ProjectUrl);
        }
        return null;
    }

    /// <summary>A download that gets no data for this long is given up: HttpClient's own timeout ends with the headers.</summary>
    public TimeSpan StallLimit { get; init; } = TimeSpan.FromSeconds(30);

    /// <summary>Downloads the update and checks its hash. Returns the zip.</summary>
    public async Task<string> DownloadAsync(Update update, IProgress<double> progress, CancellationToken cancel)
    {
        Directory.CreateDirectory(dataDir);
        var zip = Path.Combine(dataDir, "update.zip");
        using var stall = CancellationTokenSource.CreateLinkedTokenSource(cancel);
        stall.CancelAfter(StallLimit);
        try
        {
            using var response = await http.GetAsync(update.Url, HttpCompletionOption.ResponseHeadersRead, stall.Token);
            response.EnsureSuccessStatusCode();
            await using var from = await response.Content.ReadAsStreamAsync(stall.Token);
            await using var to = File.Create(zip);
            var buffer = new byte[1 << 16];
            long done = 0;
            for (int n; (n = await from.ReadAsync(buffer, stall.Token)) > 0;)
            {
                stall.CancelAfter(StallLimit);
                await to.WriteAsync(buffer.AsMemory(0, n), cancel);
                done += n;
                if (done > update.Size) break;  // not the file GitHub described
                progress.Report((double)done / update.Size);
            }
        }
        catch (OperationCanceledException) when (!cancel.IsCancellationRequested)
        {
            throw new UserError(Tr("The update's download stopped: no data arrived for a while. Check your connection and try again."));
        }
        await using (var file = File.OpenRead(zip))
            if (Convert.ToHexString(await SHA256.HashDataAsync(file, cancel)).Equals(update.Sha256, StringComparison.OrdinalIgnoreCase)) return zip;
        File.Delete(zip);
        throw new UserError(Tr("The downloaded update is damaged (its checksum doesn't match). Try again later."));
    }
}

/// <summary>
/// Replaces the running manager. Windows lets a running exe be renamed, not overwritten: the old files move to
/// update.old, the new ones take their place, and the next start deletes update.old.
/// </summary>
public static class SelfUpdate
{
    public const string ExeName = "Gyro4AllManager.exe";
    static string New(string root) => Path.Combine(root, "update.new");
    static string Old(string root) => Path.Combine(root, "update.old");

    public static void Apply(string zip, string root)
    {
        var names = new List<string>();
        try
        {
            DeleteDir(New(root));
            DeleteDir(Old(root));
            Directory.CreateDirectory(Old(root));
            ZipFile.ExtractToDirectory(zip, New(root));  // refuses entries that point outside
            if (!File.Exists(Path.Combine(New(root), ExeName)) || !File.Exists(Path.Combine(New(root), "payload", "x64", "winmm.dll")))
                throw new UserError(Tr("The downloaded update is incomplete. Download the manager by hand from the releases page."));
            names = [.. Directory.EnumerateFileSystemEntries(New(root)).Select(e => Path.GetFileName(e)!)];
            foreach (var name in names)
            {
                var current = Path.Combine(root, name);
                if (Path.Exists(current)) Directory.Move(current, Path.Combine(Old(root), name));
                Directory.Move(Path.Combine(New(root), name), current);
            }
            Directory.Delete(New(root), true);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or InvalidDataException or UserError)
        {
            Log.Write($"update: {e}");
            foreach (var name in names)
            {
                // Back to the version that was running: what arrived goes, what was there returns.
                var (current, old) = (Path.Combine(root, name), Path.Combine(Old(root), name));
                if (!Path.Exists(old)) continue;
                if (Path.Exists(current)) Directory.Move(current, Path.Combine(New(root), name));
                Directory.Move(old, current);
            }
            throw e as UserError ?? new UserError(TrF($"The manager could not replace its own files in {root}: {e.Message}"), needsAdmin: e is UnauthorizedAccessException);
        }
    }

    /// <summary>After an update: the old version may take a moment to close.</summary>
    public static async Task CleanUpAsync(string root, string dataDir)
    {
        for (var tries = 0; tries < 10 && (Directory.Exists(Old(root)) || Directory.Exists(New(root))); ++tries)
        {
            try { DeleteDir(Old(root)); DeleteDir(New(root)); File.Delete(Path.Combine(dataDir, "update.zip")); }
            catch (Exception e) when (e is IOException or UnauthorizedAccessException) { await Task.Delay(1000); }
        }
    }

    static void DeleteDir(string dir) { if (Directory.Exists(dir)) Directory.Delete(dir, true); }
}
