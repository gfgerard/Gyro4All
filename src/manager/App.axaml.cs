// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

using Avalonia;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Markup.Xaml;
using Avalonia.Threading;
using Gyro4AllManager.Core;

namespace Gyro4AllManager;

static class Program
{
    [STAThread]
    static int Main(string[] args)
    {
        AppDomain.CurrentDomain.UnhandledException += (_, e) => Log.Write($"crash: {e.ExceptionObject}");
        var app = AppBuilder.Configure<App>().UseWin32().UseSkia().UseHarfBuzz().WithInterFont();
        if (Wine.Running)
        {
            Log.Write($"start under Wine {Wine.Version}");
            // The plainest path through Wine: no Direct3D, no DirectComposition, no window for each menu (the Deck's game mode shows one window).
            app = app.With(new Win32PlatformOptions
            {
                RenderingMode = [Win32RenderingMode.Software], CompositionMode = [Win32CompositionMode.RedirectionSurface], OverlayPopups = true,
            });
        }
        return app.StartWithClassicDesktopLifetime(args);
    }
}

public sealed partial class App : Application
{
    public override void Initialize() => AvaloniaXamlLoader.Load(this);

    public override void OnFrameworkInitializationCompleted()
    {
        Dispatcher.UIThread.UnhandledException += (_, e) => Log.Write($"crash: {e.Exception}");
        if (ApplicationLifetime is IClassicDesktopStyleApplicationLifetime desktop) desktop.MainWindow = new MainWindow();
        base.OnFrameworkInitializationCompleted();
    }
}
