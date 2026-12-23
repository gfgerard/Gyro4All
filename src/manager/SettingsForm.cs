// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

using System.Globalization;
using Avalonia.Automation;
using Avalonia.Controls;
using Avalonia.Controls.Primitives;
using Avalonia.Layout;
using Avalonia.Media;
using Gyro4AllManager.Core;
using static Gyro4AllManager.Core.Texts;

namespace Gyro4AllManager;

/// <summary>The form of a game's Gyro4All.ini: one row per <see cref="GameSettings.All"/>, shown in a dialog.</summary>
sealed class SettingsForm : StackPanel
{
    sealed record Row(Setting Setting, Control Element, Button Reset, Func<string> Get, Action<string> Put, string Start, bool FromProfile);

    readonly Dictionary<string, Row> _rows = [];
    readonly InfoBar _problem = new() { Severity = Severity.Error, IsClosable = false };

    public SettingsForm(Game game)
    {
        Spacing = 14;
        Margin = new(0, 0, 20, 0);  // the scroll bar's place
        var values = GameSettings.Load(game);
        Children.Add(_problem);
        foreach (var setting in GameSettings.All)
        {
            if (setting.Section.Length > 0)
                Children.Add(new TextBlock { Text = Tr(setting.Section), Classes = { "CardTitle" }, Margin = new(0, 14, 0, 0), TextWrapping = TextWrapping.Wrap });
            var (value, fromProfile) = values[setting.Key];
            Children.Add(Add(setting, value, fromProfile).Element);
        }
        Refresh();
    }

    /// <summary>The keys the user changed, with their new values.</summary>
    public Dictionary<string, string> Changes() =>
        _rows.Values.Where(r => !r.FromProfile && r.Get() != r.Start).ToDictionary(r => r.Setting.Key, r => r.Get());

    /// <summary>False, with the reason on top, when a typed value isn't valid.</summary>
    public bool Check()
    {
        _problem.Message = _rows.Values.Where(r => r.Get() != r.Start).Select(r => r.Setting.Problem(r.Get())).FirstOrDefault(p => p.Length > 0) ?? "";
        _problem.IsOpen = _problem.Message.Length > 0;
        if (_problem.IsOpen) _problem.BringIntoView();
        return !_problem.IsOpen;
    }

    Row Add(Setting setting, string value, bool fromProfile)
    {
        var (control, get, put) = Editor(setting);
        put(value);
        control.IsEnabled = !fromProfile;
        control.VerticalAlignment = VerticalAlignment.Center;
        AutomationProperties.SetName(control, Tr(setting.Label));

        var reset = new Button { Content = Ui.Icon("UndoIcon", 12), VerticalAlignment = VerticalAlignment.Center };
        AutomationProperties.SetName(reset, TrF($"Reset {Tr(setting.Label)}"));
        ToolTip.SetTip(reset, Tr("Back to the default"));
        reset.Click += (_, _) => put(setting.Default);

        var label = new StackPanel { VerticalAlignment = VerticalAlignment.Center, Children = { new TextBlock { Text = Tr(setting.Label), TextWrapping = TextWrapping.Wrap } } };
        var help = fromProfile ? Tr("Set by this game's profile: change it there (Profile button).") : Tr(setting.Help) + (setting.Restart ? " " + Tr(GameSettings.RestartHelp) : "");
        if (help.Length > 0) label.Children.Add(new TextBlock { Text = help, Classes = { "Dim" }, FontSize = 12 });
        if (setting.Kind == SettingKind.Buttons) label.VerticalAlignment = reset.VerticalAlignment = VerticalAlignment.Top;  // a tall row
        Grid.SetColumn(control, 1);
        Grid.SetColumn(reset, 2);
        var grid = new Grid
        {
            ColumnSpacing = 12,
            ColumnDefinitions = new("*,230,40"),
            Children = { label, control, reset },
        };
        // What the control makes of the value (2 for "2.0"), so that only the user's changes count.
        return _rows[setting.Key] = new(setting, grid, reset, get, put, get(), fromProfile);
    }

    (Control, Func<string>, Action<string>) Editor(Setting setting)
    {
        switch (setting.Kind)
        {
            case SettingKind.Check:
                var toggle = new ToggleSwitch { OnContent = Tr("On"), OffContent = Tr("Off") };
                toggle.IsCheckedChanged += (_, _) => Refresh();
                return (toggle, () => toggle.IsChecked == true ? "1" : "0", v => toggle.IsChecked = v.Trim() != "0" && v.Length > 0);
            case SettingKind.Number:
                var number = new NumericUpDown { Minimum = (decimal)setting.Min, Maximum = (decimal)setting.Max, Increment = (decimal)setting.Step, ClipValueToMinMax = true };
                number.ValueChanged += (_, _) => Refresh();
                return (number, () => number.Value is { } n ? GameSettings.NumberText((double)n) : setting.Default,
                        v => number.Value = (decimal)Math.Clamp(double.TryParse(v, CultureInfo.InvariantCulture, out var d) ? d : double.Parse(setting.Default, CultureInfo.InvariantCulture), setting.Min, setting.Max));
            case SettingKind.Choice:
                return List(setting.Choices, v => Math.Max(0, Array.FindIndex(setting.Choices, c => Text.Same(c.Value, v.Trim()))));
            case SettingKind.Button:
                return List([("", Tr("(none)")), .. PadButtons.Names.Select(n => (n[0], string.Join(" / ", n.Take(2))))], v => PadButtons.Index(v) + 1);
            case SettingKind.Buttons:
                return ButtonList(setting);
            default:
                var box = new TextBox();
                box.TextChanged += (_, _) => Refresh();
                return (box, () => (box.Text ?? "").Trim(), v => box.Text = v);
        }
    }

    /// <summary>A box to type the names in, and below it every button of the pad: a click adds it to the box or takes it out.</summary>
    (Control, Func<string>, Action<string>) ButtonList(Setting setting)
    {
        var box = new TextBox();
        AutomationProperties.SetName(box, Tr(setting.Label));
        var buttons = PadButtons.Names.Select(n => new ToggleButton { Content = string.Join(" / ", n.Take(2)), FontSize = 12, Padding = new(6, 4) }).ToArray();
        void Mark() { for (var i = 0; i < buttons.Length; i++) buttons[i].IsChecked = PadButtons.Has(box.Text ?? "", i); }
        void Put(string value) { box.Text = value; Mark(); }
        box.TextChanged += (_, _) => { Mark(); Refresh(); };
        var pad = new WrapPanel { ItemSpacing = 4, LineSpacing = 4 };
        for (var i = 0; i < buttons.Length; i++)
        {
            var button = i;
            buttons[i].Click += (_, _) => Put(PadButtons.Toggle(box.Text ?? "", button));
            pad.Children.Add(buttons[i]);
        }
        return (new StackPanel { Spacing = 8, Children = { box, pad } }, () => (box.Text ?? "").Trim(), Put);
    }

    (Control, Func<string>, Action<string>) List((string Value, string Label)[] choices, Func<string, int> find)
    {
        var list = new ComboBox { HorizontalAlignment = HorizontalAlignment.Stretch };
        foreach (var choice in choices) list.Items.Add(Tr(choice.Label));
        list.SelectionChanged += (_, _) => Refresh();
        return (list, () => choices[Math.Max(0, list.SelectedIndex)].Value, v => list.SelectedIndex = find(v));
    }

    /// <summary>Shows the rows that the others' values call for, and the reset buttons of those away from their default.</summary>
    void Refresh()
    {
        if (_rows.Count < GameSettings.All.Length) return;  // still being built
        foreach (var row in _rows.Values)
        {
            row.Element.IsVisible = row.Setting.ShownWhen is not { } when || when.Test(_rows[when.Key].Get());
            row.Reset.IsVisible = !row.FromProfile && row.Get() != row.Setting.Default;
        }
    }
}
