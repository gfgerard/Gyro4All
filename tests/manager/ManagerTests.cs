// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

using System.IO.Compression;
using System.Runtime.CompilerServices;
using System.Text;
using System.Text.RegularExpressions;
using System.Xml.Linq;
using Gyro4AllManager.Core;
using Xunit;

namespace Gyro4AllManager.Tests;

/// <summary>Each test gets its own folder with a fake payload and fake games.</summary>
public sealed class ManagerTests : IDisposable
{
    // Before anything reads DataDir.Root: the tests' log lines don't go to this PC's own manager.log.
    [ModuleInitializer]
    internal static void UseOwnDataFolder() => Environment.SetEnvironmentVariable("GYRO4ALL_MANAGER_DATA", Path.Combine(Path.GetTempPath(), "g4a-manager-tests"));

    readonly string _root = Directory.CreateTempSubdirectory("g4a-manager-").FullName;
    readonly string _payload, _preset;
    static string Here(string file) => Path.Combine(AppContext.BaseDirectory, file);
    static readonly Catalog Real = new()
    {
        Tested = Catalog.ParseGames(File.ReadAllText(Here("GAMES.md"))),
        Rules = Catalog.Load("", File.ReadAllText(Here("games.json"))).Rules,
    };

    public ManagerTests()
    {
        _payload = Path.Combine(_root, "payload");
        _preset = Path.Combine(_root, "preset");
        foreach (var arch in (string[])["x64", "x86"])
        {
            Write($"payload/{arch}/winmm.dll", $"MZ\0Gyro4All 9.8.7 in %s {arch}");
            Write($"payload/{arch}/Gyro4All/gyrolib.dll", "lib");
            Write($"payload/{arch}/Gyro4All/profiles/Game-Win64-Shipping.ini", "shipped");
        }
        Write("payload/files.txt", "x64/winmm.dll\nx64/Gyro4All/gyrolib.dll\nx86/winmm.dll\nx86/Gyro4All/gyrolib.dll\n");
    }

    public void Dispose() => Directory.Delete(_root, true);

    string At(string path) => Path.Combine(_root, path.Replace('/', '\\'));
    string Write(string path, string text)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(At(path))!);
        File.WriteAllText(At(path), text);
        return At(path);
    }
    string Exe(string path, int size = 100) => Write(path, new string('x', size));

    Game Describe(string dir, string name, string store = "Steam", ManagerSettings? settings = null)
    {
        var game = new Game { Name = name, Store = store, InstallDir = At(dir) };
        Assert.True(Scanner.Describe(game, Real, settings ?? new()));
        return game;
    }

    [Fact]
    public void Heroic_pictures_are_found_by_address()
    {
        var cache = Directory.CreateDirectory(Path.Combine(_root, "images-cache")).FullName;
        const string tall = "https://example.com/tall.jpg", wide = "https://example.com/wide.jpg";
        File.WriteAllText(Path.Combine(cache, Pictures.HeroicName(tall)), "");
        var library = Path.Combine(_root, "legendary_library.json");
        File.WriteAllText(library, $$$"""
            {"library": [
              {"app_name": "abc", "art_square": "{{{tall}}}", "art_cover": "{{{wide}}}", "install": {"install_path": "D:\\Heroic\\Game"}},
              {"app_name": "none", "art_square": "https://example.com/missing.jpg"}
            ]}
            """);
        Assert.Equal("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", Pictures.HeroicName("abc"));
        var game = Assert.Single(Pictures.HeroicLibrary(library, "library", cache));
        Assert.Equal(("abc", Path.Combine(cache, Pictures.HeroicName(tall)), ""), (game.Id, game.Cover, game.Hero));
        Assert.True(Text.Same(@"D:\Heroic\Game", game.InstallDir));
    }

    [Fact]
    public void Version_is_found_anywhere_in_the_file()
    {
        var dll = Path.Combine(_root, "mark.dll");
        var mark = "Gyro4All 12.34.56 in "u8.ToArray();
        // At the start, at the end, and cut at each place between the first two pieces.
        foreach (var at in Enumerable.Range(Installer.VersionPiece - mark.Length - 1, mark.Length + 3).Append(0).Append(3 * Installer.VersionPiece + 5))
        {
            File.WriteAllBytes(dll, [.. new byte[at], .. mark]);
            Assert.Equal("12.34.56", Installer.VersionOf(dll));
        }
        File.WriteAllBytes(dll, new byte[2 * Installer.VersionPiece]);
        Assert.Equal("", Installer.VersionOf(dll));
        File.WriteAllBytes(dll, []);
        Assert.Equal("", Installer.VersionOf(dll));
    }

    [Fact]
    public void Games_list_parses()
    {
        Assert.True(Real.Tested.Count > 100);
        Assert.Equal("Alan Wake 2", Real.FindByName("Alan Wake 2")!.Name);
        Assert.Contains("ds.exe", Real.FindByName("Death Stranding Director's Cut")!.Exes);
        Assert.Contains(@"OakGame\Binaries\Win64", Real.FindByName("Borderlands® 4")!.Folders);
        Assert.Equal("Control (2019, Ultimate Edition)", Real.FindByName("Control")!.Name);
        Assert.Null(Real.FindByName("CONTROL Resonant"));
        Assert.Null(Real.FindByExe("metro.exe"));  // two games
        Assert.DoesNotContain(Real.Tested, t => t.Notes.Contains("](") || t.Notes.Contains('`') || t.Status.Contains('✅'));
    }

    /// <summary>games.json against GAMES.md: every exception the notes ask for has its rule.</summary>
    [Fact]
    public void Rules_agree_with_the_games_list()
    {
        foreach (var rule in Real.Rules)
            Assert.True(rule.Exe == "GoWEDay.exe" || Real.Tested.Any(t => t.Exes.Contains(rule.Exe)), rule.Exe);
        foreach (var row in Real.Tested.Where(t => t.Notes.Contains("renamed to version.dll") || t.Notes.Contains("as version.dll (")))
            if (row.Name != "Cyberpunk 2077")  // only with RED4ext, which holds winmm.dll
                Assert.Contains(Real.Rules, r => row.Exes.Contains(r.Exe) && r.InstallAs == "version.dll");
        foreach (var row in Real.Tested.Where(t => t.Notes.Contains("gyro4all.asi")))
            if (row.Name is not ("Far Cry 4" or "Cyberpunk 2077"))  // only when the game closes on start; only another way to install
                Assert.Contains(Real.Rules, r => row.Exes.Contains(r.Exe) && r.InstallAs == "gyro4all.asi");
    }

    [Fact]
    public void Exe_of_unreal_games()
    {
        Exe("a/Game.exe", 900);
        Exe("a/Engine/Binaries/Win64/CrashReportClient.exe", 5000);
        Exe("a/Engine/Extras/Redist/en-us/UEPrereqSetup_x64.exe", 5000);
        var shipping = Exe("a/Game/Binaries/Win64/Game-Win64-Shipping.exe", 50);
        Exe("a/Game/Binaries/Win32/Game-Win32-Shipping.exe", 80);
        Assert.Equal(shipping, Describe("a", "Game").Exe);
        // Renamed exe: the bigger starter at the top loses.
        Exe("b/Nuts.exe", 900);
        var renamed = Exe("b/Nuts/Binaries/Win64/ItTakesTwo.exe", 50);
        Assert.Equal(renamed, Describe("b", "It Takes Two").Exe);
    }

    [Fact]
    public void Exe_of_other_games()
    {
        var unity = Exe("u/Some Game.exe", 10);
        Write("u/Some Game_Data/app.info", "");
        Exe("u/UnityCrashHandler64.exe", 900);
        Exe("u/big.exe", 900);
        Assert.Equal(unity, Describe("u", "Other").Exe);
        // Named like the game, beside a bigger mod manager.
        var named = Exe("y/yakuzakiwami2_r.exe", 10);
        Exe("y/ModManager.exe", 900);
        Assert.Equal(named, Describe("y", "Yakuza Kiwami 2").Exe);
        // The folder GAMES.md names decides between two copies of a listed exe.
        Exe("n/old/NMS.exe", 900);
        var nms = Exe("n/Binaries/NMS.exe", 10);
        Assert.Equal(nms, Describe("n", "No Man's Sky").Exe);
        Directory.CreateDirectory(At("none"));
        Assert.False(Scanner.Describe(new Game { Name = "x", Store = "", InstallDir = At("none") }, Real, new()));
    }

    [Fact]
    public void Folder_rules_and_the_users_choice()
    {
        var exe = Exe("t/Titanfall2.exe");
        Directory.CreateDirectory(At("t/bin/x64_retail"));
        Assert.Equal(At("t/bin/x64_retail"), Describe("t", "Titanfall 2", "EA").TargetDir);
        Assert.Equal(At("t"), Describe("t", "Titanfall 2", "Steam").TargetDir);
        var other = Exe("t/sub/other.exe", 5);
        var settings = new ManagerSettings { ChosenExes = { [At("t").ToUpperInvariant()] = other } };
        var game = Describe("t", "Titanfall 2", "EA", settings);
        Assert.Equal((At("t/sub"), true), (game.TargetDir, game.FolderChosenByUser));
        Assert.Contains(exe, game.OtherExes);
    }

    [Theory]
    [InlineData("GoW.exe", "God of War", "version.dll")]
    [InlineData("FarCry5.exe", "Far Cry 5", "gyro4all.asi")]
    [InlineData("DOOMEternalx64vk.exe", "DOOM Eternal", "winmm.dll")]
    public void Recommended_name(string exe, string name, string expected)
    {
        Exe("g/" + exe);
        Assert.Equal(expected, Installer.DefaultName(Describe("g", name)));
    }

    [Theory]
    [InlineData("GoW.exe", "God of War", "gyro4all.asi", "version.dll")]  // not winmm.dll: the game doesn't load it
    [InlineData("GoW.exe", "God of War", "version.dll", "winmm.dll")]
    [InlineData("GoW.exe", "God of War", "winmm.dll", "version.dll", "gyro4all.asi")]
    [InlineData("FarCry5.exe", "Far Cry 5", "winmm.dll", "gyro4all.asi")]
    public void Recommended_name_is_free(string exe, string name, string expected, params string[] taken)
    {
        Exe("g/" + exe);
        foreach (var dll in taken) Write("g/" + dll, "someone else's");
        Assert.Equal(expected, Installer.DefaultName(Describe("g", name)));
    }

    [Fact]
    public void Old_runtime_is_renamed_and_given_back()
    {
        Exe("a/Game.exe");
        var game = Describe("a", "Game");
        // The fake files' text is their version.
        (RuntimeProblem, string) Find() => OldRuntime.Find(game, f => Version.TryParse(File.ReadAllText(f), out var v) ? v : null, At("system")) is var (p, files) ? (p, string.Join(' ', files)) : default;
        Assert.Equal((RuntimeProblem.Windows, ""), Find());
        Write("system/msvcp140_2.dll", "14.44");
        Write("system/msvcp140.dll", "14.29");
        Assert.Equal((RuntimeProblem.Windows, ""), Find());
        Write("a/MSVCP140.dll", "14.40");
        Assert.Equal((RuntimeProblem.None, ""), Find());
        Write("a/MSVCP140.dll", "14.16");
        Assert.Equal((RuntimeProblem.Windows, ""), Find());  // renamed, the game would get one as old
        Write("system/msvcp140.dll", "14.44");
        Write("a/msvcp140_1.dll", "14.16");  // Windows has none to take its place
        Write("a/msvcp140_2.dll", "14.16");
        Write("a/vcruntime140.dll", "14.16");
        Assert.Equal((RuntimeProblem.Game, "MSVCP140.dll msvcp140_2.dll"), Find());
        Write("a/MSVCP140.dll", "14.40");
        Assert.Equal((RuntimeProblem.Game, "msvcp140_2.dll"), Find());  // gyrolib.dll imports this one too
        Write("a/MSVCP140.dll", "14.16");

        Installer.Install(game, _payload, "winmm.dll", "", InstallSettings.Keep);
        OldRuntime.Rename(game, ["MSVCP140.dll", "msvcp140_2.dll"]);
        Assert.Equal((RuntimeProblem.None, ""), Find());
        Write("a/msvcp140.dll.bak", "the user's");
        Write("a/msvcp140_2.dll", "14.20");  // the store put it back, newer
        Installer.Remove(game, keepSettings: true);
        Assert.Equal(("14.16", "14.20", "the user's"), (File.ReadAllText(At("a/MSVCP140.dll")), File.ReadAllText(At("a/msvcp140_2.dll")), File.ReadAllText(At("a/msvcp140.dll.bak"))));
        Assert.Empty(Directory.EnumerateFiles(At("a"), "*" + OldRuntime.Suffix));

        Write("a/MSVCP140.dll", "no version");
        File.Delete(At("a/msvcp140_2.dll"));
        Assert.Equal((RuntimeProblem.None, ""), Find());
    }

    [Fact]
    public void Install_update_rename_remove()
    {
        Exe("a/Game/Binaries/Win64/Game-Win64-Shipping.exe");
        Write("preset/gyrolib.ini", "default");
        var game = Describe("a", "Game");
        var dir = game.TargetDir;
        string Read(string file) => File.ReadAllText(Path.Combine(dir, file));

        // Another mod's winmm.dll stays: version.dll is offered, and asking for winmm.dll fails before anything changes.
        File.WriteAllText(Path.Combine(dir, "winmm.dll"), "someone else's");
        Installer.Refresh(game);
        Assert.Equal("version.dll", Installer.DefaultName(game));
        Assert.Throws<UserError>(() => Installer.Install(game, _payload, "winmm.dll", _preset, InstallSettings.Keep));
        Assert.False(Directory.Exists(Path.Combine(dir, "Gyro4All")));
        Installer.Install(game, _payload, "version.dll", _preset, InstallSettings.Preset);
        Assert.Equal(("version.dll", "9.8.7", "someone else's", "default"), (game.InstalledAs, game.InstalledVersion, Read("winmm.dll"), Read(@"Gyro4All\gyrolib.ini")));

        // An update keeps the game's settings, and a copy of the profile the probe or the user changed.
        File.WriteAllText(Path.Combine(dir, @"Gyro4All\gyrolib.ini"), "mine");
        File.WriteAllText(Path.Combine(dir, @"Gyro4All\profiles\Game-Win64-Shipping.ini"), "learned");
        // Another name: one copy of ours stays, the other mod's too.
        Installer.Install(game, _payload, "gyro4all.asi", _preset, InstallSettings.Keep);
        Assert.Equal(("gyro4all.asi", "mine", "shipped", "learned"), (game.InstalledAs, Read(@"Gyro4All\gyrolib.ini"),
            Read(@"Gyro4All\profiles\Game-Win64-Shipping.ini"), Read(@"Gyro4All\profiles\Game-Win64-Shipping.ini.bak")));
        Assert.False(File.Exists(Path.Combine(dir, "version.dll")));
        // The next update that changes the profile keeps that copy; the same content isn't copied twice.
        foreach (var _ in (int[])[1, 2])
        {
            File.WriteAllText(Path.Combine(dir, @"Gyro4All\profiles\Game-Win64-Shipping.ini"), "older shipped");
            Assert.Equal("Game-Win64-Shipping.ini.2.bak", Installer.Install(game, _payload, "gyro4all.asi", _preset, InstallSettings.Keep));
        }
        Assert.Equal("", Installer.Install(game, _payload, "gyro4all.asi", _preset, InstallSettings.Keep));
        Assert.Equal(("learned", "older shipped"), (Read(@"Gyro4All\profiles\Game-Win64-Shipping.ini.bak"), Read(@"Gyro4All\profiles\Game-Win64-Shipping.ini.2.bak")));
        Assert.False(File.Exists(Path.Combine(dir, @"Gyro4All\profiles\Game-Win64-Shipping.ini.3.bak")));

        Installer.Remove(game, keepSettings: true);
        Assert.True(!game.Installed && File.Exists(Path.Combine(dir, @"Gyro4All\gyrolib.ini")) && Read("winmm.dll") == "someone else's");
        Installer.Remove(game, keepSettings: false);
        Assert.False(Directory.Exists(Path.Combine(dir, "Gyro4All")));
    }

    [Fact]
    public void A_dll_in_use_is_an_error_and_keeps_the_old_install()
    {
        Exe("a/Game.exe");
        var game = Describe("a", "Game");
        Installer.Install(game, _payload, "winmm.dll", _preset, InstallSettings.Keep);
        using (new FileStream(At("a/winmm.dll"), FileMode.Open, FileAccess.Read, FileShare.Read))
        {
            Assert.Throws<UserError>(() => Installer.Install(game, _payload, "winmm.dll", _preset, InstallSettings.Keep));
            Assert.Throws<UserError>(() => Installer.Remove(game, false));
        }
        Assert.Equal("winmm.dll", game.InstalledAs);
        Assert.True(Directory.Exists(At("a/Gyro4All")));
    }

    [Fact]
    public void A_32_bit_exe_gets_the_32_bit_build()
    {
        var pe = new byte[0x100];
        pe[0x3C] = 0x80;
        (pe[0x84], pe[0x85]) = (0x4C, 0x01);
        Directory.CreateDirectory(At("p"));
        File.WriteAllBytes(At("p/Game.exe"), pe);
        var game = Describe("p", "Game");
        Assert.True(game.X86);
        Installer.Install(game, _payload, "winmm.dll", _preset, InstallSettings.Keep);
        Assert.EndsWith("x86", File.ReadAllText(At("p/winmm.dll")));
    }

    [Fact]
    public void Anti_cheat()
    {
        Exe("n/Unknown.exe");
        Directory.CreateDirectory(At("n/EasyAntiCheat"));
        var unknown = Describe("n", "Unknown");
        Assert.Equal("EasyAntiCheat", unknown.AntiCheat);
        Assert.Throws<UserError>(() => Installer.Install(unknown, _payload, "winmm.dll", _preset, InstallSettings.Keep));
        Exe("v/GTA5_Enhanced.exe");
        Directory.CreateDirectory(At("v/BattlEye"));
        var listed = Describe("v", "Grand Theft Auto V Enhanced");  // works with BattlEye off, says GAMES.md
        Assert.Equal(("BattlEye", ""), (listed.AntiCheat, Installer.Refusal(listed)));
        foreach (var folder in (string[])["EasyAntiCheat_EOS", "EA AntiCheat", "AntiCheatExpert", "MerlinAntiCheat", "GameGuard", "XIGNCODE3", "BlackCipher"])
        {
            Exe($"o/{folder}/Binaries/Win64/Online.exe");
            Directory.CreateDirectory(At($"o/{folder}/Binaries/{folder}"));
            Assert.Equal(folder, ExeFinder.AntiCheatAbove(At($"o/{folder}/Binaries/Win64/Online.exe")));
            Assert.Equal(folder, Describe($"o/{folder}", "Online").AntiCheat);
        }
        Assert.NotEqual("", Installer.Refusal(new Game { Name = "CS2", Store = "Steam", InstallDir = "", OnlineOnly = true }));
    }

    [Fact]
    public void Preset_files_leave_out_what_answers_for_one_game()
    {
        Assert.Equal("[Gyro4All]\r\nNotices=0\r\n;Engine=Unity\r\n",
                     Installer.WithoutPerGameKeys("[Gyro4All]\r\nEngine=Unreal\r\nNotices=0\r\nXInput=2\r\n;Engine=Unity\r\n"));
        Exe("a/Game.exe");
        var game = Describe("a", "Game");
        Assert.Throws<UserError>(() => Installer.SaveSettings(game, _preset));
        Installer.Install(game, _payload, "winmm.dll", _preset, InstallSettings.Keep);
        Write("a/Gyro4All/Gyro4All.ini", "Engine=X\nNotices=0\n");
        Installer.SaveSettings(game, _preset);
        Write("a/Gyro4All/Gyro4All.ini", "changed");
        Installer.ApplySettings(game, _preset);
        Assert.Equal("Notices=0\n", File.ReadAllText(At("a/Gyro4All/Gyro4All.ini")));
        Installer.ApplySettings(game, _preset);  // twice: the game's own settings stay in the copy
        Assert.Equal("changed", File.ReadAllText(At("a/Gyro4All/Gyro4All.ini.bak")));

        // Installing again: keep, a preset, or clean (the mod creates its own on the next start).
        Write("a/Gyro4All/Gyro4All.ini", "mine");
        Installer.Install(game, _payload, "winmm.dll", _preset, InstallSettings.Keep);
        Assert.Equal("mine", File.ReadAllText(At("a/Gyro4All/Gyro4All.ini")));
        Installer.Install(game, _payload, "winmm.dll", _preset, InstallSettings.Preset);
        Assert.Equal("Notices=0\n", File.ReadAllText(At("a/Gyro4All/Gyro4All.ini")));
        Installer.Install(game, _payload, "winmm.dll", _preset, InstallSettings.Clean);
        Assert.False(Installer.HasSettings(At("a/Gyro4All")));
    }

    [Fact]
    public void Presets_are_named_copies()
    {
        Exe("a/Game.exe");
        var game = Describe("a", "Game");
        Installer.Install(game, _payload, "winmm.dll", "", InstallSettings.Keep);
        Write("a/Gyro4All/Gyro4All.ini", "Notices=0\n");
        var root = At("data");
        var settings = new ManagerSettings();
        var one = Presets.Save(settings, root, game, "  Sens   2.5 ");
        Assert.Equal(("Sens 2.5", one.Folder), (one.Name, settings.LastPreset));

        // The same name, whatever its case and spaces, is the same preset: its settings are replaced.
        Write("a/Gyro4All/Gyro4All.ini", "Notices=1\n");
        Assert.Same(one, Presets.Save(settings, root, game, "sens 2.5"));
        Assert.Equal("Notices=1\n", File.ReadAllText(Path.Combine(Presets.DirOf(root, one), "Gyro4All.ini")));
        Assert.Single(settings.Presets);
        Assert.Throws<UserError>(() => Presets.Save(settings, root, game, "   "));
        Assert.Equal(Presets.MaxName, Presets.Clean(new string('x', 99)).Length);

        // Names can be exchanged, never repeated; what isn't kept is deleted.
        var two = Presets.Save(settings, root, game, "Two");
        var three = Presets.Save(settings, root, game, "Three/..\\:*");
        Assert.Throws<UserError>(() => Presets.Update(settings, root, [(one, "A"), (two, " a ")]));
        Assert.Equal(3, settings.Presets.Count);
        Presets.Update(settings, root, [(one, "Two"), (two, "Sens 2.5")]);
        var read = ManagerSettings.Load(root);
        Assert.Equal([("Two", one.Folder), ("Sens 2.5", two.Folder)], read.Presets.Select(p => (p.Name, p.Folder)));
        Assert.Equal(("", false, true), (read.LastPreset, Directory.Exists(Presets.DirOf(root, three)), Presets.Usable(root, read.Presets[0])));

        // Files deleted by hand: refused before anything in the game changes.
        Directory.Delete(Presets.DirOf(root, one), true);
        Assert.False(Presets.Usable(root, read.Presets[0]));
        Installer.Remove(game, keepSettings: false);
        Assert.Throws<UserError>(() => Installer.Install(game, _payload, "winmm.dll", Presets.DirOf(root, one), InstallSettings.Preset));
        Assert.False(Directory.Exists(At("a/Gyro4All")));

        // settings.json edited by hand: a folder that isn't a preset's is never taken for one.
        Write("data/settings.json", """{"Presets": [{"Name": "x", "Folder": "..\\\\.."}, {"Name": "", "Folder": "0123456789ab"}, null, {"Name": "ok", "Folder": "0123456789ab"}]}""");
        Assert.Equal("ok", Assert.Single(ManagerSettings.Load(root).Presets).Name);

        // A list that can't be written stays as it was.
        using (new FileStream(At("data/settings.json"), FileMode.Open, FileAccess.Read, FileShare.None))
            Assert.ThrowsAny<Exception>(() => Presets.Save(settings, root, game.Installed ? game : Reinstalled(), "Four"));
        Assert.Equal(2, settings.Presets.Count);

        Game Reinstalled()
        {
            Installer.Install(game, _payload, "winmm.dll", "", InstallSettings.Keep);
            Write("a/Gyro4All/Gyro4All.ini", "Notices=1\n");
            return game;
        }
    }

    [Fact]
    public void The_manager_knows_a_games_preset_and_whether_it_changed()
    {
        Exe("a/Game.exe");
        Exe("b/Other.exe");
        var (game, other) = (Describe("a", "Game"), Describe("b", "Other"));
        var (root, settings) = (At("data"), new ManagerSettings());
        (Preset?, bool) Of(Game g) => Presets.Of(ManagerSettings.Load(root), root, g) is var (p, same) ? (settings.Presets.FirstOrDefault(k => k.Folder == p?.Folder), same) : default;
        foreach (var g in (Game[])[game, other]) Installer.Install(g, _payload, "winmm.dll", "", InstallSettings.Keep);
        Write("a/Gyro4All/gyrolib.ini", "# GyroLib\nschema=1\nui.menu_key=F9\nx=2.5\ncalibration.device.1.manual=1,2\n");
        Write("a/Gyro4All/Gyro4All.ini", "[Gyro4All]\nEngine=X\nNotices=0\nAdsProfileMode=\n");
        var preset = Presets.Save(settings, root, game, "One");
        Assert.Equal((preset, true), Of(game));
        Assert.Equal((null, false), Of(other));
        Installer.ApplySettings(other, Presets.DirOf(root, preset));
        Presets.Used(settings, root, other, preset);

        // What the mod changes by itself: the text, per-game keys, calibration, new settings. Then what the user changes.
        Write("b/Gyro4All/gyrolib.ini", "schema=2\nx = 2.50\nui.menu_key=F9\nnew=1\ncalibration.device.2.manual=3,4\n");
        Write("b/Gyro4All/Gyro4All.ini", "; text\n[Gyro4All]\nEngine=Y\nXInput=2\nNotices=0\n");
        Assert.Equal((preset, true), Of(other));
        Write("b/Gyro4All/gyrolib.ini", "x=3\nui.menu_key=F9\n");
        Assert.Equal((preset, false), Of(other));

        Presets.Forget(settings, root, game);
        Assert.Equal((null, false), Of(game));
        Presets.Update(settings, root, []);
        Assert.Empty(ManagerSettings.Load(root).PresetOf);
    }

    [Fact]
    public void Old_default_settings_become_a_preset_once()
    {
        var root = At("data");
        Write("data/defaults/gyrolib.ini", "a=1");
        Write("data/settings.json", """{"DefaultsFrom": "SOMA", "DefaultsFromDir": "x"}""");
        var settings = ManagerSettings.Load(root);
        Presets.ImportDefaults(settings, root);
        settings = ManagerSettings.Load(root);
        var preset = Assert.Single(settings.Presets);
        Assert.Equal(("SOMA", preset.Folder, "a=1"), (preset.Name, settings.LastPreset, File.ReadAllText(Path.Combine(Presets.DirOf(root, preset), "gyrolib.ini"))));
        Assert.True(File.Exists(At("data/defaults/gyrolib.ini")));

        Presets.Update(settings, root, []);
        settings = ManagerSettings.Load(root);
        Presets.ImportDefaults(settings, root);  // deleted by the user: it doesn't come back
        Assert.Empty(settings.Presets);
    }

    [Fact]
    public void Update_all_keeps_names_and_settings()
    {
        Game Installed(string dir, string name, string version)
        {
            Exe($"{dir}/{dir}.exe");
            Installer.Install(Describe(dir, dir), _payload, name, _preset, InstallSettings.Keep);
            Write($"{dir}/{name}", $"MZ\0Gyro4All {version} in %s");
            Write($"{dir}/Gyro4All/Gyro4All.ini", "mine");
            return Describe(dir, dir);
        }
        var (old, locked, current, newer) = (Installed("old", "version.dll", "9.8.6"), Installed("locked", "winmm.dll", "9.8.6"), Installed("current", "winmm.dll", "9.8.7"), Installed("newer", "winmm.dll", "9.10.0"));
        Exe("none/none.exe");
        Game[] all = [locked, old, current, newer, Describe("none", "none")];
        var games = all.Where(g => Installer.CanUpdate(g, "9.8.7")).ToList();
        Assert.Equal([locked, old], games);
        Assert.DoesNotContain(all, g => Installer.CanUpdate(g, ""));
        Assert.Equal([-1, -1, 0, 1, 0], all.Select(g => Math.Sign(Installer.CompareInstalled(g, "9.8.7"))));

        using (File.OpenRead(At("locked/winmm.dll")))  // the game is running
            Assert.Equal([locked], Installer.UpdateAll(games, _payload).Select(f => f.Game));
        Assert.Equal(("9.8.7", "version.dll"), (old.InstalledVersion, old.InstalledAs));
        Assert.False(File.Exists(At("old/winmm.dll")));
        Assert.Equal("mine", File.ReadAllText(At("old/Gyro4All/Gyro4All.ini")));
        Assert.Equal("9.8.6", Describe("locked", "locked").InstalledVersion);
    }

    [Fact]
    public void User_folders_and_exes_are_scanned()
    {
        var one = Exe("library/One/One.exe");
        var two = Exe("library/Two/bin/Two.exe");
        Directory.CreateDirectory(At("library/Empty"));
        var loose = Exe("loose/Loose.exe");
        var settings = new ManagerSettings { ScanFolders = [At("library"), At("gone")], AddedExes = [loose, two, At("gone.exe")] };
        var steps = new Steps();
        var (delivered, states) = (new List<Game>(), new List<string>());
        static string State(Game g) => System.Text.Json.JsonSerializer.Serialize(g);
        var all = new Scanner(Real, settings).Scan(steps, g => { delivered.Add(g); states.Add(State(g)); });
        // Each game comes once, complete: the window lets the user work on it while the scan goes on.
        Assert.Equal(all, delivered.OrderBy(g => g.Name, Scanner.ByName));
        Assert.Equal(states, delivered.Select(State));
        var games = all.Where(g => Text.IsInside(g.InstallDir, _root)).ToList();
        Assert.Equal(Enumerable.Range(1, steps.Seen.Count), steps.Seen.Select(s => s.Number));
        Assert.All(steps.Seen, s => Assert.Equal(steps.Seen.Count, s.Total));
        Assert.Contains(steps.Seen, s => s.Name == "One");
        Assert.Equal([loose, one, two], games.Select(g => g.Exe));

        // Another exe for a game added by its exe, and back to automatic.
        var right = Exe("loose/bin/Right.exe");
        Game Loose() => new Scanner(Real, settings).Scan().Single(g => Text.Same(g.InstallDir, At("loose")));
        settings.ChosenExes[At("loose")] = right;
        var changed = Loose();
        Assert.Equal((right, "Right", At("loose/bin"), true), (changed.Exe, changed.Name, changed.TargetDir, changed.FolderChosenByUser));
        settings.ChosenExes.Clear();
        Assert.Equal((loose, false), (Loose().Exe, Loose().FolderChosenByUser));
    }

    [Fact]
    public void Two_records_of_a_game_and_Epics_tools()
    {
        static Game Of(string dir, string store = "Steam", string id = "") => new() { Name = "x", Store = store, InstallDir = dir, StoreId = id };
        Assert.True(Scanner.SameGame(Of(@"Z:\home\a\.steam\steam\steamapps\common\G", id: "7"), Of(@"Z:\home\a\.local\share\Steam\steamapps\common\G", id: "7")));
        Assert.True(Scanner.SameGame(Of(@"D:\Games\GTA", id: "7"), Of(@"d:\games\gta\GTAIV", "Rockstar")));
        Assert.True(Scanner.SameGame(Of(@"D:\Games\GTA\GTAIV", "Rockstar"), Of(@"D:\Games\GTA", id: "7")));
        Assert.False(Scanner.SameGame(Of(@"D:\Games\GTA", id: "7"), Of(@"D:\Games\GTA 2", id: "8")));
        Assert.False(Scanner.SameGame(Of(@"D:\A", "GOG", "7"), Of(@"D:\B", "Epic", "7")));
        Assert.True(Scanner.IsEpicTool("UE_5.6", []) && Scanner.IsEpicTool("abc", ["public", "plugins/engine"]) && Scanner.IsEpicTool("abc", ["engines"]));
        Assert.False(Scanner.IsEpicTool("Fortnite", ["public", "games", "applications"]) || Scanner.IsEpicTool("abc", []));
    }

    [Fact]
    public void A_folder_link_is_not_followed()
    {
        Exe("a/Game.exe");
        Exe("other/Elsewhere-Win64-Shipping.exe");
        using (var link = System.Diagnostics.Process.Start(new System.Diagnostics.ProcessStartInfo("cmd.exe", $"/c mklink /J \"{At("a/link")}\" \"{At("other")}\"") { CreateNoWindow = true })!) link.WaitForExit();
        Assert.True(File.Exists(At("a/link/Elsewhere-Win64-Shipping.exe")));
        Assert.Equal([At("a/Game.exe")], ExeFinder.Find(At("a"), "Game", null, Real).Exes);
        Directory.Delete(At("a/link"));
    }

    [Fact]
    public void A_stores_damaged_record_does_not_hide_the_others()
    {
        foreach (var name in (string[])["1", "2", "3", "4"]) Write($"records/{name}.item", name == "2" ? "{ \"half" : name == "4" ? "[]" : "{ \"a\": 1 }");
        var read = new List<string>();
        using (new FileStream(At("records/1.item"), FileMode.Open, FileAccess.ReadWrite, FileShare.None))  // the store is writing it
            Scanner.EachRecord(At("records"), "*.item", file =>
            {
                using var item = System.Text.Json.JsonDocument.Parse(File.ReadAllText(file));
                if (item.RootElement.TryGetProperty("a", out _)) read.Add(Path.GetFileName(file));
            });
        Assert.Equal(["3.item"], read);
    }

    sealed class Steps : IProgress<ScanStep>
    {
        public List<ScanStep> Seen { get; } = [];
        public void Report(ScanStep step) => Seen.Add(step);
    }

    [Fact]
    public void Store_files()
    {
        const string acf = "\"AppState\"\n{\n\"name\" \"Some \\\"Game\\\"\"\n\"UserConfig\"\n{\n\"language\" \"english\"\n}\n}";
        Assert.Equal(["Some \"Game\""], Scanner.VdfValues(acf, "name"));
        Assert.Empty(Scanner.VdfValues(acf, "UserConfig"));
        Assert.Equal([@"C:\Steam", @"D:\Lib"], Scanner.VdfValues("\"0\" { \"path\" \"C:\\\\Steam\" } \"1\" { \"path\" \"D:\\\\Lib\" }", "path"));
        Assert.Equal("XboxGames", Scanner.GamingRoot([.. "RGBX"u8, 1, 0, 0, 0, .. Encoding.Unicode.GetBytes("XboxGames\0")]));
        Assert.Null(Scanner.GamingRoot([1, 2, 3]));
    }

    [Fact]
    public void Settings_survive_a_round_trip_and_a_broken_file()
    {
        var settings = new ManagerSettings { ScanFolders = ["D:\\Games"], SeenNotices = ["a"], Hidden = { "C:\\X" } };
        settings.Save(_root);
        var read = ManagerSettings.Load(_root);
        Assert.True(read.ScanFolders.SequenceEqual(settings.ScanFolders) && read.SeenNotices.Contains("a") && read.Hidden.Contains("c:\\x"));
        Write("settings.json", "{ broken");
        Assert.Empty(ManagerSettings.Load(_root).ScanFolders);
        Assert.Equal("{ broken", File.ReadAllText(At("settings.bad.json")));
    }

    [Theory]
    [InlineData("plain 2 * 3 * 4 and my_file_name.ini", "plain 2 * 3 * 4 and my_file_name.ini")]
    [InlineData("a **b** c *d* __e__ _f_", "a [B:b] c [I:d] [B:e] [I:f]")]
    [InlineData("***both*** **b *i* b**", "[BI:both] [B:b ][BI:i][B: b]")]
    [InlineData("**open and \\*escaped\\*", "**open and *escaped*")]
    [InlineData("one<br/>two<BR>three\r\n\nfour", "one|two|three||four")]
    [InlineData("- a\n* **b**\n  - c\n2) d\n-not a list", "•0 a|•0 [B:b]|•1 c|2.0 d|-not a list")]
    public void Notice_markdown(string text, string expected)
    {
        static string Show(MarkdownSpan s) => s is { Bold: false, Italic: false } ? s.Text : $"[{(s.Bold ? "B" : "")}{(s.Italic ? "I" : "")}:{s.Text}]";
        Assert.Equal(expected, string.Join("|", Markdown.Parse(text).Select(l => (l.Marker.Length > 0 ? $"{l.Marker}{l.Indent} " : "") + string.Concat(l.Spans.Select(Show)))));
    }

    [Fact]
    public void Notices_for_this_version_and_day()
    {
        const string json = """
            [ { "id": "old", "title": "Over", "until": "2026-01-01" }, { "id": "a", "title": "A", "date": "2026-12-01" },
              { "id": "b", "title": "B", "date": "2026-12-10", "min_version": "1.16.0" }, { "id": "c", "title": "C", "max_version": "1.15.0" } ]
            """;
        Assert.Equal(["b", "a"], Online.ParseNotices(json, new(1, 16, 0), new(2026, 12, 16)).Select(n => n.Id));
        // One bad entry doesn't take the others away; a bad address only loses its link.
        const string bad = """
            [ null, { "id": "t", "title": null }, { "id": "x", "title": "X", "text": null }, { "id": "u", "title": "U", "url": null },
              { "id": "half", "title": "Half", "url": "https://" }, { "id": "http", "title": "Http", "url": "http://example.com" }, { "id": "ok", "title": "Ok", "url": "https://example.com/a" } ]
            """;
        Assert.Equal([("half", false), ("http", false), ("ok", true)], Online.ParseNotices(bad, new(1, 16, 0), default).Select(n => (n.Id, n.Link is not null)));
        // The published file itself must always parse, with no id used twice: a seen id hides the second.
        var published = Online.ParseNotices(File.ReadAllText(Here("online-notices.json")), new(999, 0, 0), default);
        Assert.Equal(published.Count, published.Select(n => n.Id).Distinct().Count());
        Assert.All(published.SelectMany(n => n.Translations?.Keys.ToArray() ?? []), code => Assert.Contains(code, Texts.Languages.Select(l => l.Code)));
        // A button named in bold is called in each translation as in the window (other bold text is free).
        foreach (var notice in published)
            foreach (var code in notice.Translations?.Keys.ToArray() ?? [])
                Assert.All(Bold(notice.Text).Where(Texts.Table.ContainsKey), name => Assert.Contains(Texts.Table[name][code], Bold(notice.In(code).Text)));
        static IEnumerable<string> Bold(string text) => Markdown.Parse(text).SelectMany(l => l.Spans).Where(s => s.Bold).Select(s => s.Text);
        var translated = Online.ParseNotices("""[ { "id": "a", "title": "A", "text": "x", "translations": { "ru": { "title": "Б" }, "de": null } } ]""", new(1, 16, 0), default)[0];
        Assert.Equal(("Б", "x", "A", "A"), (translated.In("ru").Title, translated.In("ru").Text, translated.In("de").Title, translated.In("fr").Title));
    }

    [Fact]
    public void Update_is_offered_only_when_newer_and_checkable()
    {
        static string Release(string tag, string digest, string host = "github.com/gfgerard/Gyro4All") => $$"""
            { "tag_name": "{{tag}}", "html_url": "https://x", "assets": [ { "name": "Gyro4All-{{tag}}.zip", "size": 1 },
              { "name": "Gyro4All-{{tag}}-manager.zip", "size": 5, {{digest}} "browser_download_url": "https://{{host}}/releases/m.zip" } ] }
            """;
        const string hash = "\"digest\": \"sha256:AB\",";
        var update = Online.ParseRelease(Release("v1.17.0", hash), new(1, 16, 0));
        Assert.Equal((new Version(1, 17, 0), "AB", 5L), (update!.Version, update.Sha256, update.Size));
        Assert.Null(Online.ParseRelease(Release("v1.16.0", hash), new(1, 16, 0)));
        Assert.Null(Online.ParseRelease(Release("v1.17.0", ""), new(1, 16, 0)));
        Assert.Null(Online.ParseRelease(Release("v1.17.0", hash, "example.com"), new(1, 16, 0)));
    }

    sealed class Served(byte[] body) : HttpMessageHandler
    {
        protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancel) =>
            Task.FromResult(new HttpResponseMessage { Content = new ByteArrayContent(body) });
    }

    [Fact]
    public async Task A_download_with_another_hash_is_refused()
    {
        var online = new Online(new HttpClient(new Served("abc"u8.ToArray())), _root);
        const string abc = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
        var zip = await online.DownloadAsync(new(new(2, 0), "https://x/", 3, abc, ""), new Progress<double>(), default);
        Assert.Equal("abc", File.ReadAllText(zip));
        await Assert.ThrowsAsync<UserError>(() => online.DownloadAsync(new(new(2, 0), "https://x/", 3, new string('0', 64), ""), new Progress<double>(), default));
        Assert.False(File.Exists(zip));
    }

    /// <summary>A connection that answers and then sends nothing more.</summary>
    sealed class Stalled : HttpMessageHandler
    {
        sealed class Silent : MemoryStream
        {
            public override async ValueTask<int> ReadAsync(Memory<byte> buffer, CancellationToken cancel = default) { await Task.Delay(Timeout.Infinite, cancel); return 0; }
        }
        protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancel) =>
            Task.FromResult(new HttpResponseMessage { Content = new StreamContent(new Silent()) });
    }

    [Fact]
    public async Task A_stalled_download_ends_by_itself_or_when_canceled()
    {
        var update = new Update(new(2, 0), "https://x/", 3, "", "");
        var limited = new Online(new HttpClient(new Stalled()), _root) { StallLimit = TimeSpan.FromMilliseconds(50) };
        await Assert.ThrowsAsync<UserError>(() => limited.DownloadAsync(update, new Progress<double>(), default).WaitAsync(TimeSpan.FromSeconds(10)));
        using var cancel = new CancellationTokenSource(50);
        await Assert.ThrowsAnyAsync<OperationCanceledException>(() => new Online(new HttpClient(new Stalled()), _root).DownloadAsync(update, new Progress<double>(), cancel.Token).WaitAsync(TimeSpan.FromSeconds(10)));
    }

    string UpdateZip(params (string Name, string Text)[] entries)
    {
        using var zip = new ZipArchive(File.Create(At("update.zip")), ZipArchiveMode.Create);
        foreach (var (name, text) in entries)
            using (var writer = new StreamWriter(zip.CreateEntry(name).Open())) writer.Write(text);
        return At("update.zip");
    }

    [Fact]
    public async Task Self_update_swaps_the_files_or_leaves_them()
    {
        Write("app/Gyro4AllManager.exe", "old");
        Write("app/payload/x64/winmm.dll", "old");
        Write("app/payload/x64/gone.ini", "old");
        Write("app/mine.txt", "mine");
        var zip = UpdateZip(("Gyro4AllManager.exe", "new"), ("payload/x64/winmm.dll", "new"));
        // In use: the payload can't move, so the exe must come back.
        using (new FileStream(At("app/payload/x64/winmm.dll"), FileMode.Open, FileAccess.Read, FileShare.Read))
            Assert.Throws<UserError>(() => SelfUpdate.Apply(zip, At("app")));
        Assert.Equal(("old", "old"), (File.ReadAllText(At("app/Gyro4AllManager.exe")), File.ReadAllText(At("app/payload/x64/winmm.dll"))));
        SelfUpdate.Apply(zip, At("app"));
        Assert.Equal(("new", "new", "mine"), (File.ReadAllText(At("app/Gyro4AllManager.exe")), File.ReadAllText(At("app/payload/x64/winmm.dll")), File.ReadAllText(At("app/mine.txt"))));
        Assert.False(File.Exists(At("app/payload/x64/gone.ini")));
        await SelfUpdate.CleanUpAsync(At("app"), _root);
        Assert.False(Directory.Exists(At("app/update.old")) || Directory.Exists(At("app/update.new")));
        Assert.Throws<UserError>(() => SelfUpdate.Apply(UpdateZip(("readme.txt", "x")), At("app")));
        Assert.Equal("new", File.ReadAllText(At("app/Gyro4AllManager.exe")));
    }

    [Fact]
    public void Report_hides_the_users_folder()
    {
        Assert.Equal(@"at %USERPROFILE%\x and %USERPROFILE%/y", Report.Scrub(@"at c:\users\someone\x and C:/Users/Someone/y", @"C:\Users\Someone"));
        Exe("a/Game.exe");
        var game = Describe("a", "Game");
        Assert.Throws<UserError>(() => Report.Make(game, At("reports")));
        Write("a/Gyro4All/Gyro4All.log", "[1] camera: old\r\n[2] camera: confirmed\r\n");
        Write("a/Gyro4All/profiles/Game.suggested.ini", "x");
        Write("a/Gyro4All/profiles/Other.ini", "x");
        Assert.Equal("camera: confirmed", Report.LastLogLine(game, "camera: "));
        Assert.Equal("", Report.LastLogLine(game, "engine: "));
        using var zip = ZipFile.OpenRead(Report.Make(game, At("reports")));
        Assert.Equal(["Gyro4All.log", "profiles/Game.suggested.ini"], zip.Entries.Select(e => e.FullName));
        Assert.Contains("/issues/new?template=bug_report.md&title=Game%3A%20&body=", Report.BugUrl(game));
        Assert.Contains("camera%3A%20confirmed", Report.BugUrl(game));
        Assert.Contains("/issues/new?template=game_support.md&title=Support%20for%20game%3A%20Game&body=", Report.SupportUrl(game));
    }

    [Fact]
    public void Report_hides_the_linux_home()
    {
        Assert.Equal(@"Z:\home\%USER%\.local\x, /home/%USER%/y and Z:\run\media\%USER%\card", Report.Scrub(@"Z:\home\someone\.local\x, /home/someone/y and Z:\run\media\someone\card", ""));
        Assert.Equal(@"Z:\var\home\%USER%\x, /var/home/%USER%/y and /media/%USER%/disk", Report.Scrub(@"Z:\var\home\someone\x, /var/home/someone/y and /media/someone/disk", ""));
        foreach (var page in (string[])["https://example.org/home/page", "https://example.org/media/page"]) Assert.Equal(page, Report.Scrub(page, ""));
    }

    [Fact]
    public void Wine_paths_and_launch_options()
    {
        Assert.False(Wine.Running);
        Assert.Equal(@"Z:\run\media\card\SteamLibrary", Wine.WindowsPath("/run/media/card/SteamLibrary"));
        Assert.Equal(@"C:\Games", Wine.WindowsPath(@"C:\Games"));
        Assert.Equal("PROTON_ENABLE_HIDRAW=1 SDL_GAMECONTROLLER_IGNORE_DEVICES= WINEDLLOVERRIDES=\"version=n,b\" %command%", Wine.LaunchOptions("version.dll"));
        Assert.Equal(@"Z:\lib\steamapps\compatdata\42\pfx\drive_c\users\steamuser\AppData\Local", Wine.GameLocalAppData(@"Z:\lib\steamapps\common\Game", "42"));
        Assert.Equal("", Wine.GameLocalAppData(@"Z:\Games\Game", ""));
    }

    [Fact]
    public void Ini_keys_are_set_in_place()
    {
        const string ini = "; Gyro4All\r\n[Gyro4All]\r\nEngine=Unreal\r\n; Example: Notices=2 is wrong.\r\n;     StickSpeed=1, Notices=3.\r\n;StickSpeed=360\r\nNotices=1\r\n\r\n[Other]\r\nNotices=7\r\n";
        Assert.Equal("1", IniText.Get(ini, "notices", IniText.Sections));
        Assert.Null(IniText.Get(ini, "StickSpeed", IniText.Sections));
        Assert.Equal(ini.Replace("\r\nNotices=1", "\r\nNotices=0"), IniText.Set(ini, "Notices", "0", "Gyro4All"));
        Assert.Equal(ini.Replace(";StickSpeed=360", "StickSpeed=500"), IniText.Set(ini, "StickSpeed", "500", "Gyro4All"));
        Assert.Equal(ini.Replace("Notices=1\r\n", "Notices=1\r\nStickFallback=0\r\n"), IniText.Set(ini, "StickFallback", "0", "Gyro4All"));
        // An active key wins over the commented default before it.
        Assert.Equal("[Gyro4All]\n;XInput=1\nXInput=0\n", IniText.Set("[Gyro4All]\n;XInput=1\nXInput=2\n", "XInput", "0", "Gyro4All"));
        Assert.Equal("[GyroUE]\nXInput=2\n[Gyro4All]\nXInput=0\n", IniText.Set("[GyroUE]\nXInput=2\n", "XInput", "0", "Gyro4All"));
        Assert.Equal("2", IniText.Get("[GyroUE]\nXInput=2\n", "XInput", IniText.Sections));
    }

    [Fact]
    public void Game_settings_are_read_and_saved()
    {
        Exe("a/Game.exe");
        var game = Describe("a", "Game");
        Assert.Equal(("F10", true, false), (GameSettings.MenuKey(game), GameSettings.MenuOnPad(game), GameSettings.HasMenuKey(game)));
        Assert.Throws<UserError>(() => GameSettings.SetMenuKey(game, "F8"));  // no gyrolib.ini: GyroLib must write it first
        Write("a/Gyro4All/gyrolib.ini", "# GyroLib settings\nschema=0.2.0\nui.menu_key=F10\nui.gamepad_menu_shortcut=0\ncontext.101.x=1\n");
        GameSettings.SetMenuKey(game, "F8");
        Assert.Equal(("F8", false), (GameSettings.MenuKey(game), GameSettings.MenuOnPad(game)));
        GameSettings.SetMenuKey(game, "");
        Assert.Equal("# GyroLib settings\nschema=0.2.0\nui.menu_key=\nui.gamepad_menu_shortcut=0\ncontext.101.x=1\n", File.ReadAllText(At("a/Gyro4All/gyrolib.ini")));
        Assert.Equal("", GameSettings.MenuKey(game));

        Write("a/Gyro4All/Gyro4All.ini", "[Gyro4All]\r\nXInput=2\r\nNotices=0\r\n;ZoomStrength=100\r\n");
        Write("a/Gyro4All/profiles/Game.ini", "[Gyro4All]\r\nXInput=0\r\n[View.Default]\r\nNotices=1\r\n");
        var values = GameSettings.Load(game);
        Assert.Equal((("0", true), ("0", false), ("100", false)), (values["XInput"], values["Notices"], values["ZoomStrength"]));
        GameSettings.Save(game, new Dictionary<string, string> { ["ZoomStrength"] = "75", ["GyroOffButtons"] = "Y" });
        Assert.Equal("[Gyro4All]\r\nXInput=2\r\nNotices=0\r\nZoomStrength=75\r\nGyroOffButtons=Y\r\n", File.ReadAllText(At("a/Gyro4All/Gyro4All.ini")));
    }

    /// <summary>The form against the game panel's own window: the same keys, and the same limits of its sliders.</summary>
    [Fact]
    public void Form_agrees_with_the_game_panel()
    {
        var panel = File.ReadAllText(Here("settings_ui.cpp"));
        panel = panel[panel.IndexOf("void widgets(float s)", StringComparison.Ordinal)..panel.IndexOf("void expanded(", StringComparison.Ordinal)];
        var keys = System.Text.RegularExpressions.Regex.Matches(panel, "\"([A-Z][A-Za-z0-9]{5,})\"").Select(m => m.Groups[1].Value).Where(k => k != "Manual").Distinct().Order();
        Assert.Equal(keys, GameSettings.All.Select(s => s.Key).Order());
        var sliders = System.Text.RegularExpressions.Regex.Matches(panel, "slider_(?:int|float)\\([^;]*?\"(\\w+)\", (-?[\\d.]+)f?, ([\\d.]+)f?, (-?[\\d.]+)f?");
        Assert.True(sliders.Count > 10);
        foreach (System.Text.RegularExpressions.Match slider in sliders)
        {
            var setting = GameSettings.All.Single(s => s.Key == slider.Groups[1].Value);
            double Of(int group) => double.Parse(slider.Groups[group].Value, System.Globalization.CultureInfo.InvariantCulture);
            Assert.Equal((setting.Key, Of(2), Of(3), GameSettings.NumberText(Of(4))), (setting.Key, setting.Min, setting.Max, setting.Default));
        }
        var buttons = GameSettings.All.Single(s => s.Key == "GyroOffButtons");
        Assert.Equal(("", ""), (buttons.Problem("rb, Triangle"), buttons.Problem("")));
        Assert.Contains("\"Foo\"", buttons.Problem("RB,Foo"));
        var y = PadButtons.Index("Y");
        Assert.Equal(("Y", "RB,Y", "RB,Foo", ""), (PadButtons.Toggle("", y), PadButtons.Toggle("RB, ", y), PadButtons.Toggle("RB, triangle,Foo,Y", y), PadButtons.Toggle("Y", y)));
        var levels = GameSettings.All.Single(s => s.Key == "ZoomLevelsFOV");
        Assert.Equal("", levels.Problem("55, 30.5"));
        Assert.Contains("\"x\"", levels.Problem("55,x"));
    }

    [Fact]
    public void Support_of_games_by_list_and_engine()
    {
        Exe("a/Plain.exe");
        Exe("b/Proj/Binaries/Win64/Renamed.exe");
        Write("b/Proj/Content/Paks/x.pak", "");
        Exe("c/Old/Binaries/Win64/Other.exe");
        Exe("f/Binaries/Win32/Unreal3.exe");
        Write("f/WillowGame/CookedPCConsole/x.upk", "");
        Exe("d/Made.exe");
        Write("d/Made_Data/app.info", "");
        Exe("e/Made.exe");
        Write("e/Made_Data/app.info", "");
        Write("e/EasyAntiCheat/x.txt", "");
        (string, Support) Of(string dir, string name) { var game = Describe(dir, name); return (game.Engine, game.Support); }
        Assert.Equal(("", Support.No), Of("a", "Nobody Knows It"));
        Assert.Equal(("Unreal Engine", Support.Probable), Of("b", "Nobody Knows It"));
        Assert.Equal(("", Support.No), Of("c", "Nobody Knows It"));
        Assert.Equal(("Unreal Engine 3", Support.Probable), Of("f", "Nobody Knows It"));
        Assert.False(Describe("f", "Nobody Knows It").HasProbe);
        Assert.Equal(("Unity", Support.Probable), Of("d", "Nobody Knows It"));
        Assert.Equal(("Unity", Support.No), Of("e", "Nobody Knows It"));  // refused: anti-cheat, not listed
        var listed = Describe("a", "Nobody Knows It");
        listed.Tested = Real.Tested[0];
        Assert.Equal(Support.Yes, listed.Support);
    }

    [Fact]
    public void Missing_payload_files_are_named_and_stop_the_install()
    {
        Exe("game/Game.exe");
        var game = Describe("game", "Game");
        void Install() => Installer.Install(game, _payload, "winmm.dll", _preset, InstallSettings.Keep);
        Assert.Empty(Installer.MissingFiles(_payload));
        File.Delete(At("payload/x86/Gyro4All/gyrolib.dll"));
        Assert.Equal([@"x86\Gyro4All\gyrolib.dll"], Installer.MissingFiles(_payload));
        Install();  // a 64-bit game
        File.Delete(At("payload/x64/Gyro4All/gyrolib.dll"));
        Assert.Throws<UserError>(Install);
        Directory.Delete(_payload, true);
        Assert.Equal(["files.txt"], Installer.MissingFiles(_payload));
        Assert.Throws<UserError>(Install);
    }

    const string Quoted = @"""((?:[^""\\]|\\.)*)""";

    /// <summary>Every text the code and the markup show has its row in texts.json, in every language and with the same values in it.</summary>
    [Fact]
    public void Texts_are_translated()
    {
        string[] stay = ["Gyro4All", "Gyro4All Manager", "gyrolib.ini"];
        string[] attributes = ["Text", "Content", "Header", "ToolTip.Tip", "PlaceholderText", "AutomationProperties.Name"];
        var used = XDocument.Load(Here("MainWindow.axaml")).Descendants().Attributes()
            .Where(a => attributes.Contains(a.Name.LocalName) && a.Value.Any(char.IsLetter) && !a.Value.StartsWith('{') && !stay.Contains(a.Value)).Select(a => a.Value).ToHashSet();
        foreach (var source in Directory.GetFiles(Here("sources"), "*.cs").Where(f => Path.GetFileName(f) != "Texts.cs").Select(File.ReadAllText))
            foreach (Match call in Regex.Matches(source, @"\bTr(F?)\(\$?" + Quoted))
            {
                var value = 0;
                var text = Regex.Unescape(call.Groups[2].Value);
                used.Add(call.Groups[1].Length == 0 ? text : Regex.Replace(text, @"\{[^{}]*\}", _ => $"{{{value++}}}"));
            }
        foreach (var setting in GameSettings.All) used.UnionWith([setting.Label, setting.Help, setting.Section, .. setting.Choices.Select(c => c.Label)]);
        used.UnionWith([GameSettings.RestartHelp, "Folder", "Added"]);  // a game's tags
        used.Remove("");
        Assert.Empty(used.Except(Texts.Table.Keys));  // not translated
        Assert.Empty(Texts.Table.Keys.Except(used));  // no longer used
        static IEnumerable<string> Values(string text) => Regex.Matches(text, @"\{\d\}").Select(m => m.Value).Order();
        foreach (var (english, row) in Texts.Table)
        {
            Assert.Equal(Texts.Languages.Skip(1).Select(l => l.Code), row.Keys);
            Assert.All(row.Values, text => { Assert.NotEqual("", text); Assert.Equal(Values(english), Values(text)); });
        }
    }

    /// <summary>The in-game panel's languages are here, and the texts both have read the same in both.</summary>
    [Fact]
    public void Texts_agree_with_the_game_panel()
    {
        var panel = File.ReadAllText(Here("settings_text.hpp"));
        static string[] Strings(string code) =>
            [.. Regex.Matches(code, $@"(?:{Quoted}\s*)+").Select(m => string.Concat(Regex.Matches(m.Value, Quoted).Select(part => Regex.Unescape(part.Groups[1].Value))))];
        var codes = Strings(Regex.Match(panel, @"kLanguageCodes\[\w+\] = \{([^}]*)\}").Groups[1].Value);
        Assert.True(codes.Length >= 6);
        Assert.Subset(Texts.Languages.Select(l => l.Code).ToHashSet(), codes.ToHashSet());
        var shared = 0;
        foreach (var row in Regex.Split(panel[panel.IndexOf("kRows[", StringComparison.Ordinal)..], @"\{\s*Text::").Skip(1).Select(Strings))
        {
            if (row.Length < codes.Length || !Texts.Table.TryGetValue(row[0], out var texts)) continue;
            shared++;
            for (var i = 1; i < codes.Length; i++) Assert.Equal(row[i], texts[codes[i]]);
        }
        Assert.True(shared > 30, $"{shared} shared texts");
    }

    /// <summary>Every sentence of GAMES.md's status and notes has its row in notes.json, in every language and with the same values.</summary>
    [Fact]
    public void Games_list_is_translated()
    {
        static IEnumerable<string> Values(string text) => Regex.Matches(text, @"\{\d\}").Select(m => m.Value).Order();
        var missing = new List<string>();
        foreach (var row in Real.Tested)
            foreach (var (key, _) in Catalog.Sentences(row.StatusCell).Concat(Catalog.Sentences(row.NotesCell)))
                if (Texts.Notes.TryGetValue(key, out var texts))
                {
                    Assert.Equal(Texts.Languages.Skip(1).Select(l => l.Code), texts.Keys);
                    Assert.All(texts.Values, text => { Assert.NotEqual("", text); Assert.Equal(Values(key), Values(text)); });
                }
                else missing.Add(key);
        Assert.Empty(missing.Distinct());
        var game = Real.FindByName("Alan Wake 2")!;
        Assert.Equal(game.Notes, Catalog.Shown(game.NotesCell));  // English: as GAMES.md, without its markdown
        try
        {
            Texts.Language = "es";
            Assert.StartsWith("Instala junto a AlanWake2.exe, en la carpeta principal del juego. Renombra msvcp140.dll y msvcp140_2.dll", Catalog.Shown(game.NotesCell));
            Assert.Equal("Funciona", Catalog.Shown(game.StatusCell));
        }
        finally
        {
            Texts.Language = "en";
        }
    }

    [Fact]
    public void Language_of_windows_and_values()
    {
        Assert.Equal(["es", "es", "pt", "zh-CN", "zh-CN", "en", "en", "en"],
            new ushort[] { 0x0C0A, 0x080A, 0x0416, 0x0804, 0x1004, 0x0404, 0x0409, 0x0411 }.Select(Texts.FromWindows));
        Assert.Equal("fr", Texts.Choose("fr"));
        Assert.Equal("Next to game.exe", Texts.TrF($"Next to {"game.exe"}"));
        Assert.Equal("not a text of the table", Texts.Tr("not a text of the table"));
    }
}
