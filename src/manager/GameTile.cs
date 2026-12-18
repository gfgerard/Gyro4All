// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

using System.ComponentModel;
using Avalonia.Media.Imaging;
using Gyro4AllManager.Core;

namespace Gyro4AllManager;

/// <summary>A game in the list: its cover (a launcher's own copy on this PC: Steam, GOG Galaxy, Heroic; else the exe's icon) and installed version.</summary>
public sealed class GameTile(Game game, string coverPath, string heroPath) : INotifyPropertyChanged
{
    public Game Game { get; } = game;
    public string HeroPath { get; } = heroPath;
    public Bitmap? Cover { get; private set; }
    public Bitmap? Icon { get; private set; }
    public bool NoCover => Cover is null;
    public string Badge => Game.InstalledVersion;
    public bool HasBadge => Game.Installed;

    public event PropertyChangedEventHandler? PropertyChanged;

    void Raise(params string[] names) { foreach (var name in names) PropertyChanged?.Invoke(this, new(name)); }

    public void Changed() => Raise(nameof(Badge), nameof(HasBadge));

    /// <summary>Reads the pictures off the window's thread. `width`: the cover's, in the screen's pixels.</summary>
    public async Task LoadPicturesAsync(int width)
    {
        (Cover, Icon) = await Task.Run(() =>
        {
            var cover = coverPath.Length > 0 ? Read(coverPath, () => { using var file = File.OpenRead(coverPath); return Bitmap.DecodeToWidth(file, width); }) : null;
            return (cover, cover is null ? Read(Game.Exe, () => ExeIcon(Game.Exe)) : null);
        });
        Raise(nameof(Cover), nameof(Icon), nameof(NoCover));
    }

    static Bitmap? ExeIcon(string exe)
    {
        using var icon = System.Drawing.Icon.ExtractIcon(exe, 0, 96);
        if (icon is null) return null;
        using var picture = icon.ToBitmap();
        using var png = new MemoryStream();
        picture.Save(png, System.Drawing.Imaging.ImageFormat.Png);
        png.Position = 0;
        return new(png);
    }

    /// <summary>Null when the picture can't be read: a damaged one must not stop the list.</summary>
    public static Bitmap? Read(string file, Func<Bitmap?> read)
    {
        try { return read(); }
        catch (Exception e)
        {
            Log.Write($"picture of {file}: {e.Message}");
            return null;
        }
    }
}
