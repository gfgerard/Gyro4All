// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

using System.Collections.ObjectModel;
using System.Diagnostics;
using System.Text.Json;
using Avalonia;
using Avalonia.Automation;
using Avalonia.Controls;
using Avalonia.Controls.Documents;
using Avalonia.Controls.Primitives;
using Avalonia.Input.Platform;
using Avalonia.Interactivity;
using Avalonia.Layout;
using Avalonia.LogicalTree;
using Avalonia.Media;
using Avalonia.Media.Imaging;
using Avalonia.Platform;
using Avalonia.Platform.Storage;
using Avalonia.Threading;
using Gyro4AllManager.Core;
using static Gyro4AllManager.Core.Texts;

namespace Gyro4AllManager;

/// <summary>The window: the games on the left, the selected one on the right. The work is in Core.</summary>
public sealed partial class MainWindow : Window
{
    static readonly string Root = Path.GetDirectoryName(Environment.ProcessPath!)!;
    static readonly string Payload = Path.Combine(Root, "payload");
    static readonly Version ThisVersion = typeof(App).Assembly.GetName().Version is { } v ? new(v.Major, v.Minor, v.Build) : new(0, 0, 0);

    readonly ManagerSettings _settings = ManagerSettings.Load(DataDir.Root);
    readonly Catalog _catalog;
    readonly Online _online;
    // Read beside the window's start: the first time, an antivirus can hold the DLL for a second.
    readonly Task<string> _readingVersion = Task.Run(() => Installer.VersionOf(Path.Combine(Payload, "x64", "winmm.dll")));
    string _payloadVersion = "";
    bool _versionRead;
    List<GameTile> _tiles = [];                     // by name
    ObservableCollection<GameTile> _shown = [];     // those the filter and the tab let through
    GameTile? _selected;
    Update? _update;
    bool _listing;  // the list is being replaced: its selection goes and comes back
    bool _filling;  // the page is being filled: its controls' change events aren't the user's

    public MainWindow()
    {
        InitializeComponent();
        using (var rules = new StreamReader(typeof(App).Assembly.GetManifestResourceStream("games.json")!))
            _catalog = Catalog.Load(Payload, rules.ReadToEnd());
        var http = new HttpClient { Timeout = TimeSpan.FromMinutes(30) };
        http.DefaultRequestHeaders.UserAgent.ParseAdd($"Gyro4All-Manager/{ThisVersion}");
        _online = new Online(http, DataDir.Root);

        using (var logo = AssetLoader.Open(new("avares://Gyro4AllManager/logo.png"))) Logo.Source = Bitmap.DecodeToWidth(logo, 96);
        if ((Screens.ScreenFromWindow(this) ?? Screens.Primary) is { } screen)
        {
            // Room for the window's frame and title bar, which the size doesn't count.
            var (width, height) = (screen.WorkingArea.Width / screen.Scaling - 16, screen.WorkingArea.Height / screen.Scaling - 40);
            (MinWidth, MinHeight) = (Math.Min(MinWidth, width), Math.Min(MinHeight, height));
            (Width, Height) = (Math.Min(Width, width), Math.Min(Height, height));
        }
        Texts.Language = Choose(_settings.Language);
        Games.ItemsSource = _shown;
        try { Presets.ImportDefaults(_settings, DataDir.Root); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { Log.Write($"default settings not imported: {e.Message}"); }
        LanguageList.ItemsSource = Languages.Select(l => l.Name).ToList();
        LanguageList.SelectedIndex = Array.FindIndex(Languages, l => l.Code == Texts.Language);
        FindMarkupTexts();
        ShowFixedTexts();
        Opened += OnOpened;
    }

    // ---- Language -------------------------------------------------------------------------------------------------

    readonly List<(AvaloniaObject Control, AvaloniaProperty Property, string English)> _markupTexts = [];

    /// <summary>The texts of the markup, which is written in English. The menus aren't in the tree: their buttons hold them.</summary>
    void FindMarkupTexts()
    {
        AvaloniaProperty[] properties =
            [TextBlock.TextProperty, ContentControl.ContentProperty, HeaderedSelectingItemsControl.HeaderProperty, TextBox.PlaceholderTextProperty, ToolTip.TipProperty, AutomationProperties.NameProperty];
        foreach (var control in Page.GetLogicalDescendants().OfType<Control>().SelectMany(c => c is Button { Flyout: MenuFlyout menu } ? [c, .. menu.Items.OfType<Control>()] : (Control[])[c]))
            foreach (var property in properties)
                if (control.IsSet(property) && control.GetValue(property) is string text && Table.ContainsKey(text)) _markupTexts.Add((control, property, text));
    }

    /// <summary>Everything that doesn't depend on the games.</summary>
    void ShowFixedTexts()
    {
        foreach (var (control, property, english) in _markupTexts) control.SetValue(property, Tr(english));
        // Named for Chinese: the font Windows would pick by itself may be a Japanese one.
        if (Texts.Language == "zh-CN") FontFamily = new("fonts:Inter#Inter, Microsoft YaHei UI");
        else ClearValue(FontFamilyProperty);
        VersionLine.Text = TrF($"Manager {ThisVersion}");
        if (_versionRead) VersionLine.Text += "  ·  " + (_payloadVersion.Length > 0 ? TrF($"installs Gyro4All {_payloadVersion}") : Tr("no Gyro4All in its payload folder"));
        _filling = true;
        MenuKey.ItemsSource = (string[])[Tr("None"), .. Enumerable.Range(1, 24).Select(n => $"F{n}")];
        _filling = false;
    }

    void Language_Changed(object? sender, SelectionChangedEventArgs e)
    {
        if (LanguageList.SelectedIndex < 0 || Languages[LanguageList.SelectedIndex].Code is var code && code == Texts.Language) return;
        _settings.Language = Texts.Language = code;
        ShowFixedTexts();
        MessageBar.IsOpen = false;  // what it says is in the other language
        ShowUpdateBar();
        ShowUpdateCount();
        ShowList(Selected?.InstallDir);
        NoSelection.Text = Tr("Select a game on the left.");
        ShowGame();
        SaveSettings();
    }

    Game? Selected => _selected?.Game;

    async void OnOpened(object? sender, EventArgs e)
    {
        Opened -= OnOpened;
        _ = SelfUpdate.CleanUpAsync(Root, DataDir.Root);
        (_payloadVersion, _versionRead) = (await _readingVersion, true);
        ShowFixedTexts();
        await CheckPayloadAsync();
        await ScanAsync();
        await CheckUpdateAsync(asked: false);
        await ShowNoticesAsync(onlyNew: true);
    }

    /// <summary>Without all its files the manager can't install, or doesn't know the supported games.</summary>
    async Task CheckPayloadAsync()
    {
        var missing = Installer.MissingFiles(Payload);
        if (missing.Count == 0) return;
        var names = Directory.Exists(Payload) ? missing.Select(f => Path.Combine("payload", f)) : ["payload"];
        var content = new StackPanel
        {
            Spacing = 12,
            Children = { Paragraph(Installer.PayloadProblem), new ScrollViewer { MaxHeight = 200, Content = Paragraph(Tr("Missing:") + "\n" + string.Join("\n", names)) } },
        };
        if (await AskAsync(Tr("The manager's files are incomplete"), content, primary: Tr("Open the download page"), close: Tr("Close")) == DialogResult.Primary)
            Open(Online.ManagerUrl);
    }

    // ---- The list -------------------------------------------------------------------------------------------------

    Task _scan = Task.CompletedTask;
    bool _scanAgain;

    /// <summary>Looks for games. Asked for during a scan (a folder was added), another one follows it; the task ends with the last.</summary>
    Task ScanAsync()
    {
        _scanAgain = true;
        return _scan.IsCompleted ? _scan = ScanAllAsync() : _scan;
    }

    async Task ScanAllAsync()
    {
        _scanning = true;
        try
        {
            while (_scanAgain)
            {
                _scanAgain = false;
                // With an empty list the games come in one by one, ready to use. With games there, the list is replaced at the
                // end: no job can run meanwhile, as it would work on a game that leaves the list.
                _replacing = _tiles.Count > 0;
                while (_replacing && _job is { } job) await job.Task;
                ShowBusy();
                await ScanOnceAsync();
            }
        }
        finally
        {
            _scanning = _replacing = false;
            ShowBusy();
        }
    }

    readonly Queue<GameTile> _noPictures = [];
    bool _loadingPictures;

    async Task LoadPicturesAsync(IEnumerable<GameTile> tiles)
    {
        foreach (var tile in tiles) _noPictures.Enqueue(tile);
        if (_loadingPictures) return;
        _loadingPictures = true;
        try { while (_noPictures.TryDequeue(out var tile)) await tile.LoadPicturesAsync((int)Math.Ceiling(112 * RenderScaling)); }
        finally { _loadingPictures = false; }
    }

    bool _scanning, _replacing;
    TaskCompletionSource? _job;  // a change to a game, or the manager's update

    /// <summary>No job can start: there is one, or the list is about to be replaced.</summary>
    bool IsBusy => _job is not null || _replacing;

    /// <summary>One job at a time.</summary>
    void SetBusy(bool busy)
    {
        var ended = busy ? null : _job;
        _job = busy ? new(TaskCreationOptions.RunContinuationsAsynchronously) : null;
        ShowBusy();
        ended?.TrySetResult();
    }

    /// <summary>The "+" button stays during a scan: what it adds is looked for next. "Update all" needs the whole list.</summary>
    void ShowBusy()
    {
        Busy.IsVisible = IsBusy || _scanning;
        Detail.IsEnabled = !IsBusy;
        RescanButton.IsEnabled = LanguageList.IsEnabled = UpdateAllButton.IsEnabled = !IsBusy && !_scanning;
        AddButton.IsEnabled = _job is null;
    }

    async Task ScanOnceAsync()
    {
        // The scan's own copy: the window can change the lists meanwhile.
        var settings = new ManagerSettings { ScanFolders = [.. _settings.ScanFolders], AddedExes = [.. _settings.AddedExes], ChosenExes = new(_settings.ChosenExes, StringComparer.OrdinalIgnoreCase) };
        var (scanning, replacing, started) = (true, _replacing, Stopwatch.GetTimestamp());
        var progress = new Progress<ScanStep>(step =>
        {
            // Most scans take less than this: no bar that only flashes.
            if (!scanning || Stopwatch.GetElapsedTime(started).TotalMilliseconds < 500) return;
            (ScanProgress.Maximum, ScanProgress.Value) = (step.Total, step.Number);
            ScanText.Text = TrF($"Looking for games: {step.Name} ({step.Number} of {step.Total})");
            ScanPanel.IsVisible = true;
        });
        try
        {
            var arrived = new Progress<GameTile>(tile => { if (scanning && !replacing) AddTile(tile); });
            var tiles = await Task.Run(() =>
            {
                var read = new List<GameTile>();
                var pictures = Task.Run(() => new Pictures());  // while the scanner reads the stores' records
                new Scanner(_catalog, settings).Scan(progress, game =>
                {
                    var (cover, hero) = pictures.Result.For(game);
                    read.Add(new(game, cover, hero));
                    ((IProgress<GameTile>)arrived).Report(read[^1]);
                });
                return read;
            });
            if (replacing)
            {
                _tiles = [.. tiles.OrderBy(t => t.Game.Name, Scanner.ByName)];
                _noPictures.Clear();
                _ = LoadPicturesAsync(_tiles);
                ShowList(Selected?.InstallDir);
            }
            else
            {
                foreach (var tile in tiles) AddTile(tile);  // any whose report hasn't come yet
                ShowCount(scanning: false);
                if (Games.SelectedItem is null) Games.SelectedItem = _shown.FirstOrDefault();
            }
            ShowUpdateCount();
        }
        finally
        {
            scanning = false;
            ScanPanel.IsVisible = false;
        }
    }

    /// <summary>A game that the scan has just read: into its place by name, without moving the selection.</summary>
    void AddTile(GameTile tile)
    {
        if (_tiles.Contains(tile)) return;
        Insert(_tiles);
        if (Passes(tile)) Insert(_shown);
        ShowCount(scanning: true);
        if (_selected is null) NoSelection.Text = Tr("Select a game on the left.");  // no longer "Looking for games..."
        _ = LoadPicturesAsync([tile]);

        void Insert(IList<GameTile> list)
        {
            var at = list.Count;
            while (at > 0 && Scanner.ByName.Compare(list[at - 1].Game.Name, tile.Game.Name) > 0) --at;
            list.Insert(at, tile);
        }
    }

    /// <summary>The filter and the tab let it through.</summary>
    bool Passes(GameTile tile) =>
        _settings.Hidden.Contains(tile.Game.InstallDir) == (Views.SelectedItem == HiddenView) &&
        (Views.SelectedItem != InstalledView || tile.Game.Installed) &&
        (Filter.Text ?? "").Split(' ', StringSplitOptions.RemoveEmptyEntries).All(w => tile.Game.Name.Contains(w, StringComparison.CurrentCultureIgnoreCase));

    /// <summary>How many games, and why there are none: not while more may come.</summary>
    void ShowCount(bool scanning)
    {
        Count.Text = TrF($"{_shown.Count} of {_tiles.Count}");
        NoGames.IsVisible = _shown.Count == 0 && !scanning;
        NoGames.Text = _tiles.Count == 0 ? Tr("No games found. Press + and add the folder where your games are.") : Tr("No game here matches.");
    }

    /// <summary>
    /// Applies the filter and the tab; keeps the selection, or takes the first game. Not while games come in: the first one
    /// changes then, and the page must not change under the user's pointer.
    /// </summary>
    void ShowList(string? selectDir)
    {
        _listing = true;
        Games.ItemsSource = _shown = [.. _tiles.Where(Passes)];
        var arriving = _scanning && !_replacing;
        ShowCount(arriving);
        Games.SelectedItem = _shown.FirstOrDefault(t => Text.Same(t.Game.InstallDir, selectDir ?? "")) ?? (arriving ? null : _shown.FirstOrDefault());
        _listing = false;
        ShowSelected();
        if (Games.SelectedItem is { } item) Games.ScrollIntoView(item);
    }

    void Filter_Changed(object? sender, TextChangedEventArgs e) => ShowList(Selected?.InstallDir);
    void Views_Changed(object? sender, SelectionChangedEventArgs e) { if (Games is not null) ShowList(Selected?.InstallDir); }
    async void Rescan_Click(object? sender, RoutedEventArgs e) => await ScanAsync();

    List<Game> OldInstalls => [.. _tiles.Select(t => t.Game).Where(g => Installer.CanUpdate(g, _payloadVersion))];

    void ShowUpdateCount()
    {
        var count = OldInstalls.Count;
        UpdateCountText.Text = $"{count}";
        UpdateCount.IsVisible = count > 0;
        AutomationProperties.SetName(UpdateAllButton, Tr("Update all") + (count > 0 ? $" ({count})" : ""));
    }

    async void UpdateAll_Click(object? sender, RoutedEventArgs e)
    {
        if (IsBusy || _scanning) return;
        if (Installer.MissingFiles(Payload).Count > 0) { Say(Installer.PayloadProblem, Severity.Error); return; }
        var games = OldInstalls;
        if (games.Count == 0) { Say(TrF($"No game has an older Gyro4All than {_payloadVersion}.")); return; }
        var newer = _update is null ? "" : "\n\n" + TrF($"Gyro4All {_update.Version} is out: update the manager first to install that one.");
        var list = string.Join("\n", games.Select(g => $"{g.Name}  ({g.InstalledVersion})"));
        if (await AskAsync(TrF($"Update {games.Count} of your games to Gyro4All {_payloadVersion}?"), new ScrollViewer { Content = Paragraph(Tr("Your settings stay. A game profile that you edited is replaced by the new one, and yours is kept beside it as .bak. Close these games first:") + $"\n\n{list}{newer}") }, primary: Tr("Update all")) != DialogResult.Primary || IsBusy || _scanning) return;

        SetBusy(true);
        List<(Game Game, UserError Error)> failed;
        try
        {
            var progress = new Progress<Game>(g => { if (IsBusy) Say(TrF($"Updating {g.Name}...")); });
            failed = await Task.Run(() => Installer.UpdateAll(games, Payload, progress));
        }
        finally
        {
            SetBusy(false);
        }
        foreach (var tile in _tiles) tile.Changed();
        ShowUpdateCount();
        ShowGame();
        if (failed.Count == 0) Say(TrF($"Games updated to Gyro4All {_payloadVersion}: {games.Count}."), Severity.Success);
        else await FailAsync(new UserError(TrF($"Games updated: {games.Count - failed.Count} of {games.Count}. Not updated:") + "\n" + string.Join("\n", failed.Select(f => $"{f.Game.Name}: {f.Error.Message}")), failed.Any(f => f.Error.NeedsAdmin)));
    }

    void Games_Changed(object? sender, SelectionChangedEventArgs e) { if (!_listing) ShowSelected(); }

    /// <summary>Fills the page for the list's selection; nothing to do when it already shows that game.</summary>
    void ShowSelected()
    {
        if (Games.SelectedItem as GameTile == _selected) return;
        _selected = Games.SelectedItem as GameTile;
        Detail.IsVisible = _selected is not null;
        NoSelection.IsVisible = _selected is null;
        NoSelection.Text = Tr("Select a game on the left.");
        MessageBar.IsOpen = false;  // it was about the previous game
        if (_selected is null) return;
        Hero.Source = _selected.HeroPath is { Length: > 0 } hero ? GameTile.Read(hero, () => new(hero)) : null;
        Detail.Offset = default;
        ShowGame();
    }

    async void Folders_Click(object? sender, RoutedEventArgs e)
    {
        var list = new StackPanel { Spacing = 6 };
        var changed = false;
        var add = new Button { Content = Tr("Add a folder...") };
        add.Click += async (_, _) =>
        {
            if (await PickFolderAsync() is not { } folder || _settings.ScanFolders.Contains(folder, StringComparer.OrdinalIgnoreCase)) return;
            _settings.ScanFolders.Add(folder);
            changed = true;
            Fill();
        };
        Fill();
        await AskAsync(Tr("Folders to look in"), new StackPanel
        {
            Spacing = 12, Width = 480,
            Children = { Paragraph(Tr("Steam, Epic, GOG, Xbox, EA, Ubisoft and Rockstar games are found by themselves. Add here the folders with your other games: each folder inside counts as one game.")), list, add },
        }, close: Tr("Done"));
        if (!changed) return;
        SaveSettings();
        await ScanAsync();

        void Fill()
        {
            list.Children.Clear();
            foreach (var folder in _settings.ScanFolders)
            {
                var remove = new Button { Content = Tr("Remove") };
                remove.Click += (_, _) => { _settings.ScanFolders.Remove(folder); changed = true; Fill(); };
                Grid.SetColumn(remove, 1);
                list.Children.Add(new Grid
                {
                    ColumnDefinitions = new("*,Auto"),
                    Children = { new TextBlock { Text = folder, VerticalAlignment = VerticalAlignment.Center, TextWrapping = TextWrapping.Wrap }, remove },
                });
            }
        }
    }

    async void AddExe_Click(object? sender, RoutedEventArgs e)
    {
        if (await PickExeAsync("") is not { } exe) return;
        await _scan;  // the game it belongs to may still be on its way
        // Inside a game of the list, the exe is that game's; else it is a game of its own.
        if (_tiles.FirstOrDefault(t => Text.IsInside(exe, t.Game.InstallDir))?.Game is { } owner) { await ChooseExeAsync(owner, exe); return; }
        if (!_settings.AddedExes.Contains(exe, StringComparer.OrdinalIgnoreCase)) _settings.AddedExes.Add(exe);
        SaveSettings();
        Filter.Text = "";
        Views.SelectedItem = AllView;
        await ScanAsync();
        ShowList(Path.GetDirectoryName(exe));
    }

    // ---- The game's page ------------------------------------------------------------------------------------------

    void ShowGame()
    {
        if (Selected is not { } game) return;
        _filling = true;
        GameName.Text = game.Name;
        Tags.Children.Clear();
        foreach (var tag in (string[])[game.Store, game.Tested?.Engine ?? game.Engine, game.X86 ? "32-bit" : "64-bit"])
            if (tag.Length > 0) Tags.Children.Add(Chip(Tr(tag), "DimBrush"));
        var (support, color) = game.Support switch { Support.Yes => (Tr("Supported"), "GoodBrush"), Support.Probable => (Tr("Probably supported"), "WarnBrush"), _ => (Tr("Not supported"), "BadBrush") };
        Tags.Children.Add(Chip(support, color));
        HideButton.Content = _settings.Hidden.Contains(game.InstallDir) ? Tr("Show in the list again") : Tr("Hide from the list");

        State.Text = !game.Installed ? Tr("Not installed") : TrF($"{game.InstalledVersion} as {game.InstalledAs}") + Installer.CompareInstalled(game, _payloadVersion) switch
        {
            < 0 => "  ·  " + TrF($"{_payloadVersion} available"),
            > 0 => "  ·  " + TrF($"newer than this manager's {_payloadVersion}"),
            _ => "",
        };
        State.Foreground = Ui.Brush(game.Installed ? "GoodBrush" : "DimBrush");
        var refusal = Installer.Refusal(game);
        Warning.IsOpen = refusal.Length > 0 || game.AntiCheat.Length > 0;
        Warning.Severity = refusal.Length > 0 ? Severity.Error : Severity.Warning;
        Warning.Title = refusal.Length > 0 ? Tr("Not for this game") : TrF($"This game ships {game.AntiCheat}");
        Warning.Message = refusal.Length > 0 ? refusal : Tr("Play only offline, with the anti-cheat turned off. Read \"What to know\" first.");

        ShowRuntime(game);

        Folder.Text = game.TargetDir;
        FolderWhy.Text = game.FolderChosenByUser ? Tr("Chosen by you")
                         : !Text.Same(game.TargetDir, Path.GetDirectoryName(game.Exe)!) ? TrF($"Where this version of the game loads it, not next to {Path.GetFileName(game.Exe)}")
                         : TrF($"Next to {Path.GetFileName(game.Exe)}") + (game.Tested is null ? " " + Tr("(the manager's best guess: change it if the game runs another exe)") : "");

        FillFolderMenu(game);

        var recommended = Installer.RecommendedName(game);
        DllName.Items.Clear();
        foreach (var name in Installer.Names)
        {
            var taken = game.ForeignDlls.Contains(name);
            var label = name + (taken ? " " + Tr("(used by another mod)") : name == recommended ? " " + Tr("(recommended)") : "");
            DllName.Items.Add(new ComboBoxItem { Content = label, Tag = name, IsEnabled = !taken });
        }
        DllName.SelectedIndex = Array.IndexOf(Installer.Names, Installer.DefaultName(game));

        var has = Installer.HasSettings(Installer.ModDir(game));
        var presets = _settings.Presets.Where(p => Presets.Usable(DataDir.Root, p)).ToList();
        StartWith.Items.Clear();
        if (has) StartWith.Items.Add(new ComboBoxItem { Content = Tr("Keep this game's settings"), Tag = InstallSettings.Keep });
        foreach (var preset in presets) StartWith.Items.Add(new ComboBoxItem { Content = TrF($"Preset: {preset.Name}"), Tag = preset });
        StartWith.Items.Add(new ComboBoxItem { Content = Tr("Clean install"), Tag = InstallSettings.Clean });
        // The game's own settings, else the preset used last, else a clean install, which is the last of the list.
        var last = presets.FindIndex(p => p.Folder == _settings.LastPreset);
        StartWith.SelectedIndex = has ? 0 : last >= 0 ? last : StartWith.Items.Count - 1;
        FillPresetMenu(game, presets);

        SupportText.Text = game.Support switch
        {
            Support.Yes => Catalog.Shown(game.Tested!.StatusCell),
            Support.Probable when game.HasProfile => Tr("Not in the supported list, but Gyro4All ships a profile for it."),
            Support.Probable when game.Engine == "Unity" => Tr("Not in the supported list. It is a Unity game: Gyro4All looks for its camera while you play."),
            Support.Probable when game.Engine == "Unreal Engine 3" => Tr("Not in the supported list. It is an Unreal Engine 3 game: many work without any setup, but not all."),
            Support.Probable => Tr("Not in the supported list. It is an Unreal Engine game: those usually work without any setup."),
            _ when refusal.Length > 0 => refusal,
            _ => Tr("This game isn't supported yet. Ask for it: the project adds new games from these requests."),
        };
        AskSupport.IsVisible = game.Support == Support.No && refusal.Length == 0;
        NotWorking.IsVisible = game.Support != Support.No;
        // An unsupported game shows only "What to know"; with Gyro4All already in it, also the card that removes it.
        InstallCard.IsVisible = game.Support != Support.No || game.Installed;
        SettingsCard.IsVisible = game.Support != Support.No;

        var (key, onPad) = (GameSettings.MenuKey(game), GameSettings.MenuOnPad(game));
        MenuKey.SelectedItem = key.Length > 0 ? key : Tr("None");
        MenuKey.IsEnabled = GameSettings.HasMenuKey(game);
        MenuKeyNote.Text = !MenuKey.IsEnabled ? Tr("Start the game once with Gyro4All to change it.") : onPad ? Tr("Start + Select on the controller opens it too.") : key.Length == 0 ? Tr("Nothing opens the panel now.") : "";
        ProbeHelp.IsVisible = game.HasProbe;
        SetOrHide(Notes, game.Tested is null ? "" : Catalog.Shown(game.Tested.NotesCell));

        RemoveButton.IsEnabled = game.Installed;
        _filling = false;
        ShowChoices();
        _selected!.Changed();
    }

    string ChosenName => (string)((ComboBoxItem)DllName.SelectedItem!).Tag!;
    Preset? ChosenPreset => ((ComboBoxItem)StartWith.SelectedItem!).Tag as Preset;
    InstallSettings ChosenSettings => ((ComboBoxItem)StartWith.SelectedItem!).Tag is InstallSettings settings ? settings : InstallSettings.Preset;

    /// <summary>What depends on the two lists: their notes and the button's text.</summary>
    void ShowChoices()
    {
        if (_filling || Selected is not { } game || DllName.SelectedItem is null || StartWith.SelectedItem is null) return;
        if (ChosenName == Installer.Asi) _ = ShowAsiLoaderAsync(game);
        else DllNameNote.Text = game.Rule is null ? Tr("Try another name when nothing happens in the game.") : "";
        StartWithNote.Text = ChosenSettings switch
        {
            InstallSettings.Keep => PresetState.Text ?? "",
            InstallSettings.Preset when Installer.HasSettings(Installer.ModDir(game)) => Tr("Replaces this game's settings (kept as .bak)."),
            InstallSettings.Clean when Installer.HasSettings(Installer.ModDir(game)) => Tr("Starts over with Gyro4All's own settings (yours kept as .bak)."),
            InstallSettings.Clean => Tr("Starts with Gyro4All's own settings."),
            _ => "",
        };
        LaunchPanel.IsVisible = Wine.Running;
        // gyro4all.asi: what Wine has to take from the folder is the DLL of the ASI loader.
        LaunchLine.Text = Wine.LaunchOptions(ChosenName != Installer.Asi ? ChosenName : AsiLoaderName(game));
        var versions = Installer.CompareInstalled(game, _payloadVersion);
        InstallButton.Content = !game.Installed ? Tr("Install")
                                : ChosenName != game.InstalledAs ? TrF($"Change to {ChosenName}") + (versions > 0 ? " " + TrF($"(older {_payloadVersion})") : "")
                                : versions < 0 ? TrF($"Update to {_payloadVersion}") : versions > 0 ? TrF($"Install the older {_payloadVersion}") : Tr("Reinstall");
        InstallButton.IsEnabled = Installer.Refusal(game).Length == 0;
    }

    async Task ShowAsiLoaderAsync(Game game)
    {
        DllNameNote.Text = Tr("Looking for an ASI loader...");
        var loader = await FindAsiLoaderAsync(game);
        if (Selected != game || ChosenName != Installer.Asi) return;  // another game or name meanwhile
        if (loader.Length > 0) LaunchLine.Text = Wine.LaunchOptions(loader);
        DllNameNote.Text = (Installer.RuleNameTaken(game) ? TrF($"This game needs {game.Rule!.InstallAs}, used by another mod.") + " " : "") +
                           (loader.Length > 0 ? TrF($"ASI loader found: {loader}") : Tr("Needs an ASI loader, not found in this folder."));
    }

    static string AsiLoaderName(Game game) => game.Rule?.AsiLoaderName is { Length: > 0 } known ? known : "dinput8.dll";

    static Task<string> FindAsiLoaderAsync(Game game) => Task.Run(() => Installer.FindAsiLoader(game.TargetDir));

    void DllName_Changed(object? sender, SelectionChangedEventArgs e) => ShowChoices();
    void StartWith_Changed(object? sender, SelectionChangedEventArgs e) => ShowChoices();

    async void Install_Click(object? sender, RoutedEventArgs e)
    {
        if (Selected is not { } game) return;
        var (name, settings, preset) = (ChosenName, ChosenSettings, ChosenPreset);
        if (game.AntiCheat.Length > 0 && !await ConfirmAsync(TrF($"This game ships {game.AntiCheat}"),
                Tr("Gyro4All changes the game while it runs. With the anti-cheat on, or online, that can get your account banned. Play only offline, with the anti-cheat turned off as \"What to know\" says."), Tr("I will play offline only")))
            return;
        if (name == Installer.Asi && (await FindAsiLoaderAsync(game)).Length == 0 && !await AskForAsiLoaderAsync(game)) { if (Selected == game) ShowGame(); return; }
        if (await AskAboutRuntimeAsync(game, installing: true) is not { } oldFiles) return;
        var keptProfile = "";
        var done = (Wine.Running ? Tr("Installed. Set the launch options below once, then start the game and move the controller: the camera turns.") : Tr("Installed. Start the game and move the controller: the camera turns.")) + PanelHint(game);
        if (await DoAsync(game, () =>
            {
                keptProfile = Installer.Install(game, Payload, name, preset is null ? "" : Presets.DirOf(DataDir.Root, preset), settings);
                if (preset is not null) Presets.Used(_settings, DataDir.Root, game, preset);
                else if (settings == InstallSettings.Clean) Presets.Forget(_settings, DataDir.Root, game);
                OldRuntime.Rename(game, oldFiles);
            }, done) && keptProfile.Length > 0)
            Say($"{done}\n" + TrF($"This game's profile was replaced by the new one. If you had edited it, your copy is {keptProfile}, in Gyro4All\\profiles."), Severity.Success);
    }

    /// <summary>With Gyro4All in the game: before, Install asks.</summary>
    void ShowRuntime(Game game)
    {
        var problem = game.Installed ? OldRuntime.Find(game).Problem : RuntimeProblem.None;
        RuntimeWarning.IsOpen = problem != RuntimeProblem.None;
        if (problem == RuntimeProblem.None) return;
        RuntimeWarning.Title = Tr("Old Visual C++ runtime");
        RuntimeWarning.Message = problem == RuntimeProblem.Game ? Tr("The gyro stays off in this game until its old files are renamed.") : Tr("The gyro stays off until you install Microsoft's latest one.");
        if (RuntimeWarning.Body is not null) return;
        var fix = new Button { Content = Tr("Fix it...") };
        fix.Click += async (_, _) =>
        {
            if (Selected is { } now && await AskAboutRuntimeAsync(now, installing: false) is { Count: > 0 } files)
                await DoAsync(now, () => OldRuntime.Rename(now, files), Tr("Renamed. The game now uses Windows' own Visual C++ runtime."));
        };
        RuntimeWarning.Body = fix;
    }

    /// <summary>The files of the game to rename, none to go on without it; null to stop.</summary>
    async Task<List<string>?> AskAboutRuntimeAsync(Game game, bool installing)
    {
        var (problem, files) = OldRuntime.Find(game);
        if (problem == RuntimeProblem.None) return [];
        var ours = problem == RuntimeProblem.Game;
        var (names, arch) = (string.Join(", ", files), game.X86 ? "x86" : "x64");
        var answer = await AskAsync(Tr("Old Visual C++ runtime"), Paragraph(ours
            ? TrF($"This game brings an old Visual C++ runtime ({names}). With it, Gyro4All turns the gyro off.") + "\n\n" +
              TrF($"The manager can rename these files (adding {OldRuntime.Suffix}), so the game uses Windows' newer ones. Removing Gyro4All gives them back. Close the game first if it is running.")
            : TrF($"Windows' Visual C++ runtime is missing or too old, and Gyro4All needs it. Install Microsoft's latest Visual C++ Redistributable ({arch}), then come back.")),
            primary: ours ? Tr("Rename them") : Tr("Open the download page"), secondary: installing ? ours ? Tr("Install without renaming") : Tr("Install anyway") : "");
        if (answer == DialogResult.Secondary) return [];
        if (answer != DialogResult.Primary) return null;
        if (ours) return files;
        Open(Online.RuntimeUrl);
        return null;
    }

    /// <summary>True to install without an ASI loader.</summary>
    async Task<bool> AskForAsiLoaderAsync(Game game)
    {
        var loaderName = AsiLoaderName(game);
        var zip = game.X86 ? "Ultimate-ASI-Loader.zip" : "Ultimate-ASI-Loader_x64.zip";
        var answer = await AskAsync(Tr("This game needs an ASI loader"), Paragraph(
            TrF($"{Installer.Asi} doesn't load by itself: an ASI loader in the game's folder starts it, and there is none.") + "\n\n" +
            TrF($"1. Download {zip} from Ultimate ASI Loader's page (a free project by ThirteenAG).") + "\n" +
            (game.Rule?.AsiLoaderName is { Length: > 0 } ? TrF($"2. Put its DLL in this folder, named {loaderName}:")
             : TrF($"2. Put its DLL in this folder, named {loaderName} (or another name its page lists, if the game doesn't load that one):")) + $"\n{game.TargetDir}\n" +
            Tr("3. Come back and install.")),
            primary: Tr("Open the download page"), secondary: Tr("Install without it"));
        if (answer != DialogResult.Primary) return answer == DialogResult.Secondary;
        Open(Online.AsiLoaderUrl);
        Open(game.TargetDir);
        return false;
    }

    async void Remove_Click(object? sender, RoutedEventArgs e)
    {
        if (Selected is not { } game) return;
        var answer = await AskAsync(TrF($"Remove Gyro4All from {game.Name}?"), Paragraph(
            Tr("\"Keep my settings\" removes only the DLL that loads Gyro4All: your settings, profiles and logs stay for the next install.") + " " +
            Tr("\"Remove everything\" also deletes this folder, which can't be undone:") + "\n" + Path.Combine(game.TargetDir, "Gyro4All")),
            primary: Tr("Keep my settings"), secondary: Tr("Remove everything"));
        if (answer == DialogResult.None) return;
        await DoAsync(game, () =>
        {
            Installer.Remove(game, answer == DialogResult.Primary);
            if (answer == DialogResult.Secondary) Presets.Forget(_settings, DataDir.Root, game);
        }, Tr("Removed."));
    }

    MenuFlyout FolderMenu => (MenuFlyout)FolderButton.Flyout!;

    // With the page, not when the menu opens: Avalonia doesn't show a menu that is empty at that moment.
    void FillFolderMenu(Game game)
    {
        FolderMenu.Items.Clear();
        foreach (var exe in game.OtherExes)
            Item(TrF($"Next to {Path.GetRelativePath(game.InstallDir, exe)}"), async () => await ChooseExeAsync(game, exe));
        if (FolderMenu.Items.Count > 0) FolderMenu.Items.Add(new Separator());
        Item(Tr("Choose the game's exe..."), async () => { if (await PickExeAsync(game.InstallDir) is { } exe) await ChooseExeAsync(game, exe); });
        if (game.FolderChosenByUser) Item(Tr("Back to automatic"), async () => await ChooseExeAsync(game, ""));

        void Item(string text, Action click)
        {
            var item = new MenuItem { Header = text };
            item.Click += (_, _) => click();
            FolderMenu.Items.Add(item);
        }
    }

    async Task ChooseExeAsync(Game game, string exe)
    {
        if (game.Installed && (exe.Length == 0 || !Text.Same(Path.GetDirectoryName(exe)!, game.TargetDir)) &&
            !await ConfirmAsync(Tr("Gyro4All is installed in the current folder"), Tr("It stays there: remove it first if you don't want two copies."), Tr("Change anyway")))
            return;
        if (exe.Length > 0) _settings.ChosenExes[game.InstallDir] = exe;
        else _settings.ChosenExes.Remove(game.InstallDir);
        SaveSettings();
        await ScanAsync();
        ShowList(game.InstallDir);
    }

    void Hide_Click(object? sender, RoutedEventArgs e)
    {
        if (Selected is not { } game) return;
        if (!_settings.Hidden.Remove(game.InstallDir)) _settings.Hidden.Add(game.InstallDir);
        SaveSettings();
        ShowList(null);
    }

    void GameFolder_Click(object? sender, RoutedEventArgs e) { if (Selected is { } game) Open(game.TargetDir); }

    async void CopyLaunch_Click(object? sender, RoutedEventArgs e)
    {
        if (Clipboard is null || LaunchLine.Text is not { } line) return;
        await Clipboard.SetTextAsync(line);
        Say(Tr("Copied. Paste it in the game's launch options in Steam."), Severity.Success);
    }

    void Play_Click(object? sender, RoutedEventArgs e)
    {
        if (Selected is not { } game) return;
        if (Wine.Running && game.Launch.Length == 0)
        {
            Say(Tr("Start this game from its own launcher: from here it would run in the manager's Wine prefix, not in its own."), Severity.Warning);
            return;
        }
        // The store's own link when there is one, else the exe from its own folder.
        if (game.Launch.Length > 0 ? Open(game.Launch) : Open(game.Exe, Path.GetDirectoryName(game.Exe)))
            Say(game.Installed ? TrF($"Starting {game.Name} with Gyro4All.") + PanelHint(game) : TrF($"Starting {game.Name} without Gyro4All (not installed)."));
    }

    static string PanelHint(Game game) => GameSettings.MenuKey(game) is { Length: > 0 } key ? " " + TrF($"{key} opens its settings.") : "";

    async void MenuKey_Changed(object? sender, SelectionChangedEventArgs e)
    {
        if (_filling || Selected is not { } game || MenuKey.SelectedItem is not string chosen) return;
        var key = MenuKey.SelectedIndex == 0 ? "" : chosen;
        await DoAsync(game, () => GameSettings.SetMenuKey(game, key), key.Length > 0 ? TrF($"{key} now opens the panel in {game.Name}.") : TrF($"No key opens the panel in {game.Name} now."));
    }

    async void ModSettings_Click(object? sender, RoutedEventArgs e)
    {
        if (Selected is not { } game) return;
        if (!GameSettings.HasModIni(game)) { Say(NotYet("Gyro4All.ini"), Severity.Warning); return; }
        var form = new SettingsForm(game);
        var answer = await AskAsync(TrF($"Gyro4All settings: {game.Name}"), new ScrollViewer { Content = form, Width = 680 }, primary: Tr("Save"), secondary: Tr("Open the file"), check: form.Check);
        if (answer == DialogResult.Secondary) Open(Path.Combine(Installer.ModDir(game), "Gyro4All.ini"));
        if (answer != DialogResult.Primary || form.Changes() is not { Count: > 0 } changes) return;
        await DoAsync(game, () => GameSettings.Save(game, changes), Tr("Saved. If the game is running, the settings that say so need a restart."));
    }

    static string NotYet(string file) => TrF($"{file} isn't there yet: Gyro4All creates it the first time the game runs with it.");

    void OpenFile_Click(object? sender, RoutedEventArgs e)
    {
        if (Selected is not { } game) return;
        var what = (string)((Button)sender!).Tag!;
        var file = Path.Combine(Installer.ModDir(game), what == "profile" ? Path.Combine("profiles", game.ExeStem + ".ini") : what);
        if (File.Exists(file)) Open(file);
        else Say(what == "profile" ? Tr("This game has no profile: it uses the generic camera.") : NotYet(what), Severity.Warning);
    }

    // ---- Presets --------------------------------------------------------------------------------------------------

    MenuFlyout PresetMenu => (MenuFlyout)PresetButton.Flyout!;

    // With the page, as FillFolderMenu.
    void FillPresetMenu(Game game, List<Preset> presets)
    {
        PresetMenu.Items.Clear();
        foreach (var preset in presets)
            Item(preset.Name.Replace("_", "__"), () => UsePresetAsync(game, preset));  // a single one marks an access key
        if (presets.Count > 0) PresetMenu.Items.Add(new Separator());
        Item(Tr("Manage presets..."), () => ManagePresetsAsync(game));
        SetOrHide(PresetState, Presets.Of(_settings, DataDir.Root, game) switch
        {
            (null, _) => "",
            ({ } used, true) => TrF($"Preset in use: {used.Name}"),
            ({ } used, false) => TrF($"Preset in use: {used.Name}, with changes (in this game or in the preset)"),
        });
        PresetButton.IsVisible = _settings.Presets.Count > 0;
        PresetsNote.IsVisible = _settings.Presets.Count == 0;

        void Item(string text, Func<Task> click)
        {
            var item = new MenuItem { Header = text };
            item.Click += async (_, _) => await click();
            PresetMenu.Items.Add(item);
        }
    }

    async Task UsePresetAsync(Game game, Preset preset)
    {
        if (!game.Installed) { Say(Tr("Install Gyro4All in this game first."), Severity.Warning); return; }
        if (!await ConfirmAsync(TrF($"Use the preset {preset.Name} in {game.Name}?"), Tr("It replaces this game's settings, which are kept as .bak. Close the game first if it is running."), Tr("Use it"))) return;
        await DoAsync(game, () =>
        {
            Installer.ApplySettings(game, Presets.DirOf(DataDir.Root, preset));
            Presets.Used(_settings, DataDir.Root, game, preset);
        }, TrF($"The preset {preset.Name} is now in this game (its old settings are kept as .bak)."));
    }

    static TextBox PresetName(string name)
    {
        var box = new TextBox { Text = name, MaxLength = Presets.MaxName };
        AutomationProperties.SetName(box, Tr("Preset name"));
        return box;
    }

    static TextBlock ErrorText() => new() { TextWrapping = TextWrapping.Wrap, Foreground = Ui.Brush("BadBrush"), IsVisible = false };

    async void SavePreset_Click(object? sender, RoutedEventArgs e)
    {
        if (Selected is not { } game) return;
        if (!Installer.HasSettings(Installer.ModDir(game))) { Say(Tr("This game has no settings yet. Install Gyro4All, start the game once, set it up with F10, then try again."), Severity.Warning); return; }
        var presets = _settings.Presets.ToList();
        var (box, note, error) = (PresetName(""), new TextBlock { Classes = { "Dim" }, TextWrapping = TextWrapping.Wrap }, ErrorText());
        box.PlaceholderText = Tr("For example: gyro always on, sens 2.5");
        // A new one first: an existing preset is only replaced when the user picks it.
        var target = new ComboBox { ItemsSource = (string[])[Tr("New preset"), .. presets.Select(p => p.Name)], SelectedIndex = 0, HorizontalAlignment = HorizontalAlignment.Stretch, IsVisible = presets.Count > 0 };
        AutomationProperties.SetName(target, Tr("Save in"));
        target.SelectionChanged += (_, _) =>
        {
            box.IsVisible = Known() is null;
            SetOrHide(note, Known() is null ? "" : TrF($"Its settings are replaced with those of {game.Name}. Games where you already used it don't change."));
            SetOrHide(error, "");
        };
        SetOrHide(note, "");
        box.AttachedToVisualTree += (_, _) => Dispatcher.UIThread.Post(() => box.Focus());
        var content = new StackPanel
        {
            Spacing = 12, Width = 480,
            Children = { Paragraph(Tr("A preset is a copy of these settings with a name. Use it in any game, or choose it when you install.")), target, box, note, error },
        };
        if (await AskAsync(TrF($"Save the settings of {game.Name} as a preset"), content, primary: Tr("Save"), check: Check) != DialogResult.Primary) return;
        var name = Known()?.Name ?? Presets.Clean(box.Text);
        await DoAsync(game, () => Presets.Save(_settings, DataDir.Root, game, name), TrF($"Preset {name} saved: use it in any game, or choose it when you install Gyro4All."));

        Preset? Known() => target.SelectedIndex > 0 ? presets[target.SelectedIndex - 1] : null;

        bool Check()
        {
            SetOrHide(error, Known() is null ? Presets.Problem([.. presets.Select(p => p.Name), box.Text ?? ""]) : "");
            return !error.IsVisible;
        }
    }

    /// <summary>Names and deletions are applied together with Save, so two presets can also exchange their names.</summary>
    async Task ManagePresetsAsync(Game game)
    {
        var (list, error) = (new StackPanel { Spacing = 6 }, ErrorText());
        var rows = new List<(Preset Preset, TextBox Name)>();
        foreach (var preset in _settings.Presets)
        {
            var row = (Preset: preset, Name: PresetName(preset.Name));
            var delete = new Button { Content = Tr("Delete") };
            AutomationProperties.SetName(delete, $"{Tr("Delete")}: {preset.Name}");
            Grid.SetColumn(delete, 1);
            var line = new StackPanel { Spacing = 2, Children = { new Grid { ColumnSpacing = 8, ColumnDefinitions = new("*,Auto"), Children = { row.Name, delete } } } };
            if (!Presets.Usable(DataDir.Root, preset)) line.Children.Add(new TextBlock { Classes = { "Dim" }, FontSize = 12, Text = Tr("Its files are missing: it can't be used.") });
            delete.Click += (_, _) => { rows.Remove(row); list.Children.Remove(line); };
            rows.Add(row);
            list.Children.Add(line);
        }
        var content = new StackPanel
        {
            Spacing = 12, Width = 480, Margin = new(0, 0, 16, 0),
            Children = { Paragraph(Tr("Change the names or delete presets, then press Save. Games where you already used one don't change.")), list, error },
        };
        if (await AskAsync(Tr("Manage presets"), new ScrollViewer { Content = content }, primary: Tr("Save"), check: Check) != DialogResult.Primary) return;
        var kept = rows.Select(r => (r.Preset, r.Name.Text ?? "")).ToList();
        await DoAsync(game, () => Presets.Update(_settings, DataDir.Root, kept), Tr("Presets saved."));

        bool Check()
        {
            SetOrHide(error, Presets.Problem(rows.Select(r => r.Name.Text ?? "")));
            return !error.IsVisible;
        }
    }

    async void Report_Click(object? sender, RoutedEventArgs e)
    {
        if (Selected is not { } game) return;
        var zip = "";
        if (!await DoAsync(game, () => zip = Report.Make(game, DataDir.Reports), "")) return;
        var answer = await AskAsync(Tr("The report is ready"), Paragraph(
            $"{zip}\n\n" + Tr("It holds this game's Gyro4All settings, logs and profile. Your Windows user folder was replaced by %USERPROFILE%; the logs still name the game's folder. Look inside before you send it.") + "\n\n" +
            Tr("Next, a GitHub form opens in your browser, already filled in. Drag the zip into it, add what happens in the game and submit it (needs a GitHub account). Nothing is sent until you do.")),
            primary: Tr("Open the form and show the zip"), secondary: Tr("Only show the zip"), close: Tr("Close"));
        if (answer == DialogResult.None) return;
        if (answer == DialogResult.Primary) Open(Report.BugUrl(game));
        Process.Start("explorer.exe", $"/select,\"{zip}\"");
    }

    void AskSupport_Click(object? sender, RoutedEventArgs e) { if (Selected is { } game) Open(Report.SupportUrl(game)); }

    // ---- Notices and new versions ---------------------------------------------------------------------------------

    async void Notices_Click(object? sender, RoutedEventArgs e) => await ShowNoticesAsync(onlyNew: false);

    async Task ShowNoticesAsync(bool onlyNew)
    {
        var notices = await _online.NoticesAsync(ThisVersion);
        if (onlyNew) notices = [.. notices.Where(n => !_settings.SeenNotices.Contains(n.Id))];
        if (notices.Count == 0)
        {
            if (!onlyNew) Say(Tr("There are no notices."));
            return;
        }
        var list = new StackPanel { Spacing = 12, Margin = new(0, 0, 16, 0) };  // the scroll bar's place
        foreach (var notice in notices)
        {
            // Every user gets the same notices at start: whatever is wrong with one, the manager must not close.
            try { list.Children.Add(NoticeCard(notice.In(Texts.Language))); }
            catch (Exception e) { Log.Write($"notice {notice.Id}: {e}"); }
        }
        await AskAsync(Tr("Notices"), new ScrollViewer { Content = list, Width = 720, MaxHeight = 560 }, close: Tr("Close"));
        _settings.SeenNotices.UnionWith(notices.Select(n => n.Id));
        SaveSettings();
    }

    static Border NoticeCard(Notice notice)
    {
        var header = new Grid { ColumnSpacing = 16, ColumnDefinitions = new("*,Auto") };
        header.Children.Add(new TextBlock { Text = notice.Title, Classes = { "CardTitle" }, TextWrapping = TextWrapping.Wrap });
        if (notice.Date is { } date)
        {
            var day = new TextBlock { Text = date.ToString("yyyy-MM-dd"), Classes = { "Dim" }, VerticalAlignment = VerticalAlignment.Center };
            Grid.SetColumn(day, 1);
            header.Children.Add(day);
        }
        var card = new StackPanel { Spacing = 8, Children = { header } };
        if (notice.Text.Length > 0) card.Children.Add(MarkdownText(notice.Text));
        if (notice.Link is { } link) card.Children.Add(new HyperlinkButton { Content = Tr("Read more"), NavigateUri = link, Padding = new(0) });
        return new() { Classes = { "Card" }, Child = card };
    }

    static StackPanel MarkdownText(string text)
    {
        var lines = new StackPanel { Spacing = 2 };
        foreach (var line in Markdown.Parse(text))
        {
            if (line.Spans.Count == 0) { lines.Children.Add(new Border { Height = 6 }); continue; }
            var words = new SelectableTextBlock { TextWrapping = TextWrapping.Wrap };
            foreach (var span in line.Spans)
                words.Inlines!.Add(new Run
                {
                    Text = span.Text, FontWeight = span.Bold ? FontWeight.Bold : FontWeight.Normal,
                    FontStyle = span.Italic ? FontStyle.Italic : FontStyle.Normal,
                });
            if (line.Marker.Length == 0) { lines.Children.Add(words); continue; }
            var item = new Grid { ColumnSpacing = 8, Margin = new(8 + 20 * line.Indent, 0, 0, 0), ColumnDefinitions = new("Auto,*") };
            item.Children.Add(new TextBlock { Text = line.Marker, MinWidth = 12 });
            Grid.SetColumn(words, 1);
            item.Children.Add(words);
            lines.Children.Add(item);
        }
        return lines;
    }

    async void CheckUpdate_Click(object? sender, RoutedEventArgs e) => await CheckUpdateAsync(asked: true);

    async Task CheckUpdateAsync(bool asked)
    {
        try { _update = await _online.LatestAsync(ThisVersion); }
        catch (Exception e) when (e is HttpRequestException or TaskCanceledException or JsonException or KeyNotFoundException or InvalidOperationException)
        {
            Log.Write($"update check: {e.Message}");
            if (asked) Say(Tr("Could not ask GitHub for the latest version. Check your connection and try again."), Severity.Error);
            return;
        }
        if (_update is null)
        {
            if (asked) Say(TrF($"You have the latest version ({ThisVersion})."));
            return;
        }
        ShowUpdateBar();
        UpdateBar.IsOpen = true;
    }

    void ShowUpdateBar()
    {
        if (_update is null) return;
        UpdateBar.Title = TrF($"Gyro4All {_update.Version} is available");
        UpdateBar.Message = TrF($"The manager downloads it ({_update.Size / 1048576} MB), replaces itself and starts again. Your games change only when you press Update on their page.");
        UpdateNotes.NavigateUri = new(_update.Page);
    }

    CancellationTokenSource? _download;

    void UpdateCancel_Click(object? sender, RoutedEventArgs e) => _download?.Cancel();

    async void Update_Click(object? sender, RoutedEventArgs e)
    {
        if (_update is not { } update || IsBusy) return;
        // It replaces the payload and closes the window: no install at the same time.
        SetBusy(true);
        UpdateButton.IsEnabled = false;
        UpdateProgress.IsVisible = UpdateCancel.IsVisible = true;
        UpdateBar.IsClosable = false;  // it holds the Cancel button
        using var download = _download = new();
        try
        {
            var zip = await _online.DownloadAsync(update, new Progress<double>(p => UpdateProgress.Value = p), download.Token);
            download.Token.ThrowIfCancellationRequested();
            UpdateCancel.IsVisible = false;  // the files' swap isn't left half done
            await Task.Run(() => SelfUpdate.Apply(zip, Root));
            Process.Start(new ProcessStartInfo(Path.Combine(Root, SelfUpdate.ExeName)) { UseShellExecute = true });
            Close();
        }
        catch (OperationCanceledException) { Say(Tr("Update canceled: nothing was changed.")); }
        catch (Exception error) when (error is UserError or HttpRequestException or IOException or UnauthorizedAccessException)
        {
            Log.Write($"update: {error}");
            await FailAsync(error as UserError ?? new UserError(TrF($"The update could not be downloaded: {error.Message}")));
        }
        finally
        {
            SetBusy(false);
            UpdateButton.IsEnabled = true;
            UpdateProgress.IsVisible = UpdateCancel.IsVisible = false;
            UpdateBar.IsClosable = true;
            _download = null;
        }
    }

    // ---- Helpers --------------------------------------------------------------------------------------------------

    /// <summary>Runs a change off the window's thread, shows its result and the game's new state. False on an error.</summary>
    async Task<bool> DoAsync(Game game, Action action, string done)
    {
        if (_replacing) await _scan;  // it began while a question about this game was open
        SetBusy(true);
        UserError? error = null;
        try { await Task.Run(action); }
        catch (UserError e) { error = e; }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            Log.Write(e.ToString());
            error = new UserError(e.Message, e is UnauthorizedAccessException);
        }
        finally
        {
            SetBusy(false);
        }
        // The list may hold a newer copy of the game.
        if (_tiles.FirstOrDefault(t => Text.Same(t.Game.InstallDir, game.InstallDir)) is { } tile)
        {
            if (tile.Game != game) Installer.Refresh(tile.Game);
            if (tile == _selected) ShowGame();
            else tile.Changed();
        }
        ShowUpdateCount();
        if (error is not null) await FailAsync(error);
        else if (done.Length > 0) Say(done, Severity.Success);
        return error is null;
    }

    async Task FailAsync(UserError error)
    {
        Log.Write($"error: {error.Message}");
        Say(error.Message, Severity.Error);
        if (!error.NeedsAdmin || Environment.IsPrivilegedProcess || Wine.Running) return;  // Wine has no administrator to ask
        if (!await ConfirmAsync(Tr("Windows refused the change"), error.Message, Tr("Restart the manager as administrator"))) return;
        try
        {
            Process.Start(new ProcessStartInfo(Environment.ProcessPath!) { UseShellExecute = true, Verb = "runas" });
            Close();
        }
        catch (System.ComponentModel.Win32Exception) { }  // the user said no to Windows' prompt
    }

    void Say(string text, Severity severity = Severity.Informational)
    {
        (MessageBar.Message, MessageBar.Severity, MessageBar.IsOpen) = (text, severity, true);
    }

    void SaveSettings()
    {
        try { _settings.Save(DataDir.Root); }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException) { Say(TrF($"The manager's settings could not be saved: {e.Message}"), Severity.Error); }
    }

    Task<DialogResult> AskAsync(string title, Control content, string primary = "", string secondary = "", string? close = null, Func<bool>? check = null) =>
        Dialogs.ShowAsync(title, content, primary, secondary, close ?? Tr("Cancel"), check);

    async Task<bool> ConfirmAsync(string title, string text, string yes) => await AskAsync(title, Paragraph(text), primary: yes) == DialogResult.Primary;

    static SelectableTextBlock Paragraph(string text) => new() { Text = text, TextWrapping = TextWrapping.Wrap };

    static Border Chip(string text, string brush) => new()
    {
        Background = Ui.Brush("CardBrush"), BorderBrush = Ui.Brush("LineBrush"), BorderThickness = new(1), CornerRadius = new(6), Padding = new(10, 3, 10, 4),
        Child = new TextBlock { Text = text, FontSize = 12, Foreground = Ui.Brush(brush) },
    };

    static void SetOrHide(TextBlock block, string text) => (block.Text, block.IsVisible) = (text, text.Length > 0);

    async Task<string?> PickExeAsync(string folder)
    {
        var picked = await StorageProvider.OpenFilePickerAsync(new()
        {
            Title = Tr("Choose the game's exe"), FileTypeFilter = [new(Tr("Programs")) { Patterns = ["*.exe"] }],
            SuggestedStartLocation = folder.Length > 0 ? await StorageProvider.TryGetFolderFromPathAsync(folder) : null,
        });
        return picked.Count > 0 ? picked[0].TryGetLocalPath() : null;
    }

    async Task<string?> PickFolderAsync()
    {
        var picked = await StorageProvider.OpenFolderPickerAsync(new() { Title = Tr("Choose a folder") });
        return picked.Count > 0 ? picked[0].TryGetLocalPath() : null;
    }

    /// <summary>Opens a file, folder or link with Windows' own program for it.</summary>
    bool Open(string target, string? workingDir = null)
    {
        try
        {
            Process.Start(new ProcessStartInfo(target) { UseShellExecute = true, WorkingDirectory = workingDir ?? "" });
            return true;
        }
        catch (Exception e) when (e is System.ComponentModel.Win32Exception or FileNotFoundException)
        {
            Say(TrF($"Could not open {target}: {e.Message}"), Severity.Error);
            return false;
        }
    }

    void Link_Click(object? sender, RoutedEventArgs e) => Open((string)((MenuItem)sender!).Tag!);

    void DataFolder_Click(object? sender, RoutedEventArgs e)
    {
        Directory.CreateDirectory(DataDir.Root);
        Open(DataDir.Root);
    }
}
