// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

using Avalonia;
using Avalonia.Automation;
using Avalonia.Controls;
using Path = Avalonia.Controls.Shapes.Path;
using Avalonia.Input;
using Avalonia.Layout;
using Avalonia.Media;

namespace Gyro4AllManager;

public enum Severity { Informational, Success, Warning, Error }

/// <summary>A message across the page: a title, a text, and maybe buttons (Body) under them.</summary>
public sealed class InfoBar : Border
{
    readonly TextBlock _title = new() { FontWeight = FontWeight.SemiBold, TextWrapping = TextWrapping.Wrap };
    readonly TextBlock _message = new() { TextWrapping = TextWrapping.Wrap };
    readonly StackPanel _texts;
    readonly Button _close = new() { Content = Ui.Icon("CloseIcon", 10), Background = Brushes.Transparent, BorderThickness = default, VerticalAlignment = VerticalAlignment.Top, Padding = new(8) };

    public InfoBar()
    {
        Padding = new(16, 10);
        CornerRadius = new(4);
        IsVisible = false;
        _texts = new() { Spacing = 4, VerticalAlignment = VerticalAlignment.Center, Children = { _title, _message } };
        AutomationProperties.SetName(_close, "Close");
        _close.Click += (_, _) => IsOpen = false;
        Grid.SetColumn(_close, 1);
        Child = new Grid { ColumnDefinitions = new("*,Auto"), ColumnSpacing = 12, Children = { _texts, _close } };
        AutomationProperties.SetLiveSetting(_message, AutomationLiveSetting.Polite);
        (Title, Message, Severity) = ("", "", Severity.Informational);
    }

    public string Title { get => _title.Text ?? ""; set => (_title.Text, _title.IsVisible) = (value, value.Length > 0); }
    public string Message { get => _message.Text ?? ""; set => (_message.Text, _message.IsVisible) = (value, value.Length > 0); }
    public bool IsOpen { get => IsVisible; set => IsVisible = value; }
    public bool IsClosable { get => _close.IsVisible; set => _close.IsVisible = value; }
    public Severity Severity
    {
        get;
        set => Background = new SolidColorBrush(Color.Parse((field = value) switch { Severity.Success => "#1D3A2D", Severity.Warning => "#43351B", Severity.Error => "#442726", _ => "#1B2636" }));
    }
    public Control? Body { get; set { field = value; if (value is not null) _texts.Children.Add(value); } }
}

public enum DialogResult { None, Primary, Secondary }

/// <summary>Over the whole page, for one dialog at a time. Not a window of its own: the Steam Deck's game mode shows only one.</summary>
public sealed class DialogLayer : Panel
{
    readonly SemaphoreSlim _one = new(1);

    public DialogLayer()
    {
        IsVisible = false;
        Background = new SolidColorBrush(Color.Parse("#A0000000"));
        KeyboardNavigation.SetTabNavigation(this, KeyboardNavigationMode.Cycle);
    }

    /// <summary>Enter presses the primary button (the close one when there is none), Escape the close one. `check`: false keeps it open.</summary>
    public async Task<DialogResult> ShowAsync(string title, Control content, string primary, string secondary, string close, Func<bool>? check)
    {
        await _one.WaitAsync();
        var focused = TopLevel.GetTopLevel(this)?.FocusManager?.GetFocusedElement();
        try
        {
            var answer = new TaskCompletionSource<DialogResult>(TaskCreationOptions.RunContinuationsAsynchronously);
            var buttons = new StackPanel { Orientation = Orientation.Horizontal, Spacing = 8, HorizontalAlignment = HorizontalAlignment.Right };
            if (primary.Length > 0) Add(primary, DialogResult.Primary);
            if (secondary.Length > 0) Add(secondary, DialogResult.Secondary);
            Add(close, DialogResult.None);
            var main = (Button)buttons.Children[0];
            main.IsDefault = true;
            main.Classes.Add("accent");
            ((Button)buttons.Children[^1]).IsCancel = true;

            var body = content as ScrollViewer ?? new ScrollViewer { Content = content };
            body.Margin = new(24, 0);
            Grid.SetRow(body, 1);
            var strip = new Border { Child = buttons, Padding = new(24, 16), Background = new SolidColorBrush(Color.Parse("#202020")) };
            Grid.SetRow(strip, 2);
            var card = new Border
            {
                // Windows' own greys, not the page's blue: the cards inside (the notices) stand out against them.
                Background = new SolidColorBrush(Color.Parse("#2B2B2B")), BorderBrush = new SolidColorBrush(Color.Parse("#454545")), BorderThickness = new(1),
                CornerRadius = new(8), ClipToBounds = true, Margin = new(24), MaxWidth = 800, MinWidth = 360,
                HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center,
                Child = new Grid
                {
                    RowDefinitions = new("Auto,*,Auto"), RowSpacing = 16,
                    Children = { new TextBlock { Text = title, FontSize = 20, FontWeight = FontWeight.SemiBold, TextWrapping = TextWrapping.Wrap, Margin = new(24, 20, 24, 0) }, body, strip },
                },
            };
            AutomationProperties.SetName(card, title);
            Children.Add(card);
            IsVisible = true;
            main.Focus();
            return await answer.Task;

            void Add(string text, DialogResult result)
            {
                var button = new Button { Content = text };
                button.Click += (_, _) => { if (result != DialogResult.Primary || check is null || check()) answer.TrySetResult(result); };
                buttons.Children.Add(button);
            }
        }
        finally
        {
            Children.Clear();
            IsVisible = false;
            (focused as InputElement)?.Focus();
            _one.Release();
        }
    }
}

static class Ui
{
    public static Path Icon(string key, double size = 14) => new() { Classes = { "Icon" }, Data = (Geometry)Resource(key), Width = size, Height = size };
    public static IBrush Brush(string key) => (IBrush)Resource(key);
    static object Resource(string key) => Application.Current!.FindResource(key) ?? throw new KeyNotFoundException(key);
}
