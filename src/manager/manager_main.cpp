// Gyro4AllManager.exe: the window. Lists the installed games (manager_core.cpp), installs, updates and removes Gyro4All
// in each, keeps base settings for new installs and prepares a report for the project's issue tracker. Drawn with the
// same ImGui, font and dark style as the in-game settings panel (src/panel/panel_main.cpp), on its own D3D11 device
// (ImGui's example_win32_directx11). No control is ever disabled: a click that can't do its job says what to do.
#include "manager_core.hpp"

#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"

#include <windows.h>

#include <commdlg.h>
#include <d3d11.h>
#include <shellapi.h>

#include <chrono>
#include <future>

using namespace gyro4all::manager;

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);

namespace {

ID3D11Device* g_device = nullptr;
ID3D11DeviceContext* g_context = nullptr;
IDXGISwapChain* g_swapchain = nullptr;
ID3D11RenderTargetView* g_target = nullptr;
UINT g_resize_width = 0, g_resize_height = 0;
HWND g_hwnd = nullptr;

Paths g_paths;
std::vector<Game> g_games;
std::future<std::vector<Game>> g_scan;
std::string g_selected;        // the selected game's install folder (survives a rescan)
std::string g_wanted_proxy;    // the DLL name picked for the selected game's next install
std::string g_engine_line, g_camera_line;  // the selected game's last session, from its log
std::string g_message;
bool g_message_is_error = false;
fs::path g_report_zip;
char g_filter[128] = "";

const ImVec4 kError(1.0f, 0.47f, 0.42f, 1.0f), kGood(0.45f, 0.86f, 0.75f, 1.0f), kDim(0.62f, 0.62f, 0.62f, 1.0f);

void say(const std::string& text, bool error = false) {
    g_message = text;
    g_message_is_error = error;
}

// The result of a core call: its error, or `done`.
void report(const std::string& error, const char* done) { say(error.empty() ? done : error, !error.empty()); }

void open(const fs::path& target) { ShellExecuteW(g_hwnd, L"open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }

void open_url(const std::string& url) { open(from_utf8(url)); }

void show_in_explorer(const fs::path& file) {
    const std::wstring args = L"/select,\"" + file.wstring() + L"\"";
    ShellExecuteW(g_hwnd, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
}

// Opens a file of the game's Gyro4All folder, or says why it isn't there yet.
void open_or_say(const fs::path& file, const char* missing) {
    std::error_code ec;
    if (fs::exists(file, ec)) open(file);
    else say(missing, true);
}

void start_scan() {
    if (!g_scan.valid()) g_scan = std::async(std::launch::async, scan, g_paths);
}

Game* selected_game() {
    for (Game& game : g_games)
        if (utf8(game.install_dir) == g_selected) return &game;
    return nullptr;
}

void select(const Game& game) {
    g_selected = utf8(game.install_dir);
    g_wanted_proxy.clear();
    g_engine_line = last_log_line(game, "engine: ");
    g_camera_line = last_log_line(game, "camera: ");
}

void add_game_dialog() {
    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW dialog{sizeof(dialog)};
    dialog.hwndOwner = g_hwnd;
    dialog.lpstrFilter = L"Game exe (*.exe)\0*.exe\0";
    dialog.lpstrFile = file;
    dialog.nMaxFile = MAX_PATH;
    dialog.lpstrTitle = L"Choose the game's exe (the folder where other mods go)";
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&dialog)) return;
    add_exe(g_paths, file);
    g_selected = utf8(fs::path(file).parent_path());
    start_scan();
}

std::string lower(std::string text) {
    for (char& c : text)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return text;
}

void row(const char* label, const std::string& value, const ImVec4* color = nullptr) {
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::TextColored(kDim, "%s", label);
    ImGui::TableNextColumn();
    if (color) ImGui::PushStyleColor(ImGuiCol_Text, *color);
    ImGui::TextWrapped("%s", value.c_str());
    if (color) ImGui::PopStyleColor();
}

void draw_list(float width) {
    ImGui::BeginChild("list", ImVec2(width, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_NavFlattened);
    ImGui::SetNextItemWidth(-1);
    ImGui::InputTextWithHint("##filter", "Search", g_filter, sizeof(g_filter));
    if (ImGui::Button("Rescan")) start_scan();
    ImGui::SameLine();
    if (ImGui::Button("Add a game...")) add_game_dialog();
    ImGui::Separator();
    if (g_scan.valid()) ImGui::TextColored(kDim, "Looking for games...");
    else if (g_games.empty())
        ImGui::TextWrapped("No games found in Steam, Epic or GOG. Press \"Add a game...\" and choose the game's exe.");
    const std::string filter = lower(g_filter);
    // Name (cut when too long) and the installed version.
    if (ImGui::BeginTable("games", 2)) {
        ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("version", ImGuiTableColumnFlags_WidthFixed);
        for (const Game& game : g_games) {
            if (!filter.empty() && lower(game.name).find(filter) == std::string::npos) continue;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            const std::string id = game.name + "##" + utf8(game.install_dir);
            if (ImGui::Selectable(id.c_str(), utf8(game.install_dir) == g_selected, ImGuiSelectableFlags_SpanAllColumns)) select(game);
            ImGui::TableNextColumn();
            ImGui::TextColored(kGood, "%s", game.version.c_str());
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();
}

void draw_game(Game& game, const std::string& payload_version) {
    const fs::path mod = mod_dir(game);
    const std::string stem = utf8(game.exe.stem());
    ImGui::SeparatorText(game.name.c_str());
    if (ImGui::BeginTable("facts", 2, ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupColumn("label");
        ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch);
        row("Store", game.store);
        row("Game exe", utf8(game.exe) + (game.x86 ? "  (32-bit)" : "  (64-bit)"));
        if (game.version.empty()) row("Gyro4All", "not installed");
        else if (!payload_version.empty() && game.version != payload_version)
            row("Gyro4All", game.version + " as " + game.proxy + "  -  " + payload_version + " is ready to install", &kGood);
        else row("Gyro4All", game.version + " as " + game.proxy, &kGood);
        if (!game.tested.empty()) row("Support", game.tested, &kGood);
        if (!game.notes.empty()) row("What to know", game.notes);
        if (game.tested.empty())
            row("Support", game.has_profile ? "Tested: a profile for this game ships with Gyro4All."
                       : game.engine == "Unreal" ? "Unreal Engine: usually works with no profile."
                       : game.engine == "Unity" ? "Unity: Gyro4All looks for the camera by itself while you play."
                       : "Not known yet. It may work; if the camera doesn't follow the gyro, see \"Not working?\" below.");
        if (!game.anti_cheat.empty())
            row("Anti-cheat", game.anti_cheat + " found: Gyro4All is for offline single-player games only and won't be installed here.", &kError);
        if (!g_engine_line.empty()) row("Last session", g_engine_line);
        if (!g_camera_line.empty()) row("", g_camera_line);
        ImGui::EndTable();
    }

    ImGui::Spacing();
    const char* install_label = game.version.empty() ? "Install" : game.version != payload_version ? "Update" : "Reinstall";
    if (ImGui::Button(install_label)) report(install(game, g_paths, g_wanted_proxy), "Installed. Start the game and move the controller; F10 opens the settings.");
    ImGui::SameLine();
    if (ImGui::Button("Remove...")) {
        if (game.proxy.empty()) say("Gyro4All is not installed in this game.");
        else ImGui::OpenPopup("Remove Gyro4All");
    }
    ImGui::SameLine();
    if (ImGui::Button("Play")) {
        // The store's own link when there is one, else the exe from its own folder.
        if (!game.launch.empty()) open_url(game.launch);
        else ShellExecuteW(g_hwnd, L"open", game.exe.c_str(), nullptr, game.exe.parent_path().c_str(), SW_SHOWNORMAL);
        say("Starting " + game.name + (game.proxy.empty() ? " without Gyro4All (not installed)." : " with Gyro4All: F10 opens its settings."));
    }
    ImGui::SameLine();
    if (ImGui::Button("Open the game's folder")) open(game.exe.parent_path());

    // The proxy's name: winmm.dll, or version.dll when winmm.dll doesn't load or another mod owns it.
    const std::string current = !g_wanted_proxy.empty() ? g_wanted_proxy : !game.proxy.empty() ? game.proxy
                                : game.foreign_winmm ? "version.dll" : "winmm.dll";
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(kDim, "Installed as");
    for (const char* name : {"winmm.dll", "version.dll"}) {
        ImGui::SameLine();
        if (!ImGui::RadioButton(name, current == name) || current == name) continue;
        g_wanted_proxy = name;
        if (game.proxy.empty()) say(std::string("Gyro4All will be installed as ") + name + ".");
        else report(install(game, g_paths, name), "Reinstalled under the new name.");
    }
    ImGui::SameLine();
    ImGui::TextColored(kDim, "(try version.dll when nothing happens in the game)");

    ImGui::SeparatorText("Settings of this game");
    const char* first_run = "Not there yet: Gyro4All creates it the first time the game runs with it.";
    if (ImGui::Button("Gyro4All.ini")) open_or_say(mod / "Gyro4All.ini", first_run);
    ImGui::SameLine();
    if (ImGui::Button("gyrolib.ini")) open_or_say(mod / "gyrolib.ini", first_run);
    ImGui::SameLine();
    if (ImGui::Button("Game profile"))
        open_or_say(mod / "profiles" / from_utf8(stem + ".ini"),
                    "This game has no profile: it uses the generic camera. The camera probe writes one when it finds the game's own camera.");
    ImGui::SameLine();
    if (ImGui::Button("Log")) open_or_say(mod / "Gyro4All.log", "No log yet: start the game once with Gyro4All installed.");
    if (ImGui::Button("Apply the base settings")) report(apply_base(game, g_paths), "The base settings now apply to this game.");
    ImGui::SameLine();
    if (ImGui::Button("Use this game's settings as the base"))
        report(save_base_from(game, g_paths), "Saved. New installs start with these settings.");
    ImGui::TextColored(kDim, "Sensitivity, activation and the rest are set in the game with F10 (or Start + Select).");

    ImGui::SeparatorText("Not working?");
    ImGui::TextWrapped("Play for a minute and turn the camera with the stick, then with the gyro. If the camera doesn't follow, "
                       "Gyro4All's probe starts by itself and tries to find the camera (follow the messages at the top of the "
                       "game window, in windowed or borderless mode). Then send the result to the author: with what the probe "
                       "found, the game can be supported for everyone.");
    if (ImGui::Button("Report this game to the author...")) {
        const std::string error = make_report(game, g_paths, g_report_zip);
        if (error.empty()) ImGui::OpenPopup("Report ready");
        else say(error, true);
    }

    ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 34, 0));
    if (ImGui::BeginPopupModal("Remove Gyro4All", nullptr, ImGuiWindowFlags_NoResize)) {
        ImGui::TextWrapped("Remove Gyro4All from %s?", game.name.c_str());
        ImGui::TextWrapped("\"Keep my settings\" removes only the DLL that loads Gyro4All: the game runs without it, and "
                           "your settings, profiles and logs stay in its Gyro4All folder.");
        ImGui::Spacing();
        bool close = ImGui::Button("Cancel");
        ImGui::SameLine();
        for (const bool keep : {true, false}) {
            if (ImGui::Button(keep ? "Remove, keep my settings" : "Remove everything")) {
                report(remove(game, keep), "Removed.");
                close = true;
            }
            ImGui::SameLine();
        }
        if (close) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::SetNextWindowSize(ImVec2(ImGui::GetFontSize() * 34, 0));
    if (ImGui::BeginPopupModal("Report ready", nullptr, ImGuiWindowFlags_NoResize)) {
        ImGui::TextWrapped("The report is ready: %s", utf8(g_report_zip).c_str());
        ImGui::TextWrapped("It holds this game's Gyro4All settings, logs and profile, nothing else. Your Windows user folder "
                           "was replaced by %%USERPROFILE%%; the logs still name the game's folder. Look inside before you send it.");
        ImGui::TextWrapped("Next: a GitHub form opens in your browser, already filled in. Drag the zip into it, add what "
                           "happens in the game, and submit it (needs a GitHub account). Nothing is sent until you do.");
        ImGui::Spacing();
        if (ImGui::Button("Open the form and show the zip")) {
            open_url(issue_url(game));
            show_in_explorer(g_report_zip);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Only show the zip")) {
            show_in_explorer(g_report_zip);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Close")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

void draw_base() {
    ImGui::TextWrapped("Base settings are the Gyro4All.ini (mod settings) and gyrolib.ini (sensitivity, activation, curves...) "
                       "every new install starts with. A game that already has its own settings keeps them; \"Apply the base "
                       "settings\" on the Games tab replaces them on request.");
    ImGui::TextWrapped("To make them: set up one game the way you like with F10 in the game, then select it on the Games tab "
                       "and press \"Use this game's settings as the base\".");
    ImGui::Spacing();
    for (const char* ini : {"Gyro4All.ini", "gyrolib.ini"}) {
        const fs::path file = g_paths.base() / ini;
        std::error_code ec;
        const bool exists = fs::exists(file, ec);
        if (ImGui::Button(ini)) open_or_say(file, "No base settings yet: see above how to make them.");
        ImGui::SameLine();
        ImGui::TextColored(exists ? kGood : kDim, exists ? "saved" : "none yet: new installs start with Gyro4All's defaults");
    }
    if (ImGui::Button("Forget the base settings")) {
        std::error_code ec;
        const bool had = fs::remove_all(g_paths.base(), ec) > 0;
        say(ec ? "Could not delete " + utf8(g_paths.base()) + ": close the editor that has a file open."
               : had ? "Deleted. New installs start with Gyro4All's defaults." : "There were no base settings.", bool(ec));
    }
}

void draw_help() {
    ImGui::TextWrapped("1. Pick a game on the Games tab and press Install. Gyro4All goes next to the game's exe: one DLL and a "
                       "Gyro4All folder. Nothing else is changed.");
    ImGui::TextWrapped("2. Start the game. Once you control your character, move the controller: the camera turns. F10 (or "
                       "Start + Select) opens the settings panel.");
    ImGui::TextWrapped("3. Close other controller tools (DS4Windows, DSX, reWASD) while you play.");
    ImGui::TextWrapped("Offline single-player games only. Never use Gyro4All in online or anti-cheat protected games.");
    ImGui::Spacing();
    if (ImGui::Button("Supported games")) open_url("https://gfgerard.github.io/Gyro4All/GAMES.html");
    ImGui::SameLine();
    if (ImGui::Button("Problems?")) open_url("https://gfgerard.github.io/Gyro4All/TROUBLESHOOTING.html");
    ImGui::SameLine();
    if (ImGui::Button("Project page")) open_url("https://github.com/gfgerard/Gyro4All");
}

void draw(const std::string& payload_version) {
    if (g_scan.valid() && g_scan.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        g_games = g_scan.get();
        if (Game* game = selected_game()) select(*game);
        else if (!g_games.empty()) select(g_games.front());
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::Begin("Gyro4All Manager", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus);
    const float footer = ImGui::GetFrameHeightWithSpacing() * 2;
    ImGui::BeginChild("body", ImVec2(0, -footer), ImGuiChildFlags_NavFlattened);
    if (ImGui::BeginTabBar("tabs")) {
        if (ImGui::BeginTabItem("Games")) {
            draw_list(ImGui::GetFontSize() * 20);
            ImGui::SameLine();
            ImGui::BeginChild("game", ImVec2(0, 0), ImGuiChildFlags_NavFlattened);
            if (Game* game = selected_game()) draw_game(*game, payload_version);
            else ImGui::TextColored(kDim, g_scan.valid() ? "Looking for games..." : "Select a game on the left.");
            ImGui::EndChild();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Base settings")) {
            draw_base();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Help")) {
            draw_help();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::EndChild();
    ImGui::Separator();
    if (!g_message.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, g_message_is_error ? kError : kGood);
        ImGui::TextWrapped("%s", g_message.c_str());
        ImGui::PopStyleColor();
    } else {
        ImGui::TextColored(kDim, payload_version.empty() ? "Gyro4All Manager (no Gyro4All in its payload folder)"
                                                         : ("Gyro4All Manager - installs Gyro4All " + payload_version).c_str());
    }
    ImGui::End();
}

void create_target() {
    ID3D11Texture2D* back = nullptr;
    g_swapchain->GetBuffer(0, IID_PPV_ARGS(&back));
    if (!back) return;
    g_device->CreateRenderTargetView(back, nullptr, &g_target);
    back->Release();
}

bool create_device(HWND hwnd) {
    DXGI_SWAP_CHAIN_DESC desc{};
    desc.BufferCount = 2;
    desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.OutputWindow = hwnd;
    desc.SampleDesc.Count = 1;
    desc.Windowed = TRUE;
    desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL level;
    // The GPU, else Windows' software renderer (a remote session, a broken driver).
    for (const D3D_DRIVER_TYPE driver : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP})
        if (SUCCEEDED(D3D11CreateDeviceAndSwapChain(nullptr, driver, nullptr, 0, levels, 2, D3D11_SDK_VERSION, &desc,
                                                    &g_swapchain, &g_device, &level, &g_context))) {
            create_target();
            return g_target != nullptr;
        }
    return false;
}

LRESULT WINAPI window_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wparam, lparam)) return 1;
    switch (msg) {
    case WM_SIZE:
        if (wparam != SIZE_MINIMIZED) g_resize_width = LOWORD(lparam), g_resize_height = HIWORD(lparam);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    g_paths.root = fs::path(self).parent_path();
    const std::string payload_version = our_version(g_paths.payload(false) / "winmm.dll");

    ImGui_ImplWin32_EnableDpiAwareness();
    const float scale = ImGui_ImplWin32_GetDpiScaleForMonitor(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY));
    WNDCLASSEXW window_class{sizeof(window_class), CS_CLASSDC, window_proc, 0, 0, instance};
    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    window_class.lpszClassName = L"Gyro4AllManager";
    RegisterClassExW(&window_class);
    g_hwnd = CreateWindowW(window_class.lpszClassName, L"Gyro4All Manager", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                           int(1100 * scale), int(720 * scale), nullptr, nullptr, instance, nullptr);
    if (!create_device(g_hwnd)) {
        MessageBoxW(g_hwnd, L"Gyro4All Manager needs Direct3D 11, which did not start on this PC.", L"Gyro4All Manager", MB_ICONERROR);
        return 1;
    }
    ShowWindow(g_hwnd, SW_SHOWDEFAULT);
    UpdateWindow(g_hwnd);

    // As the in-game panel: ImGui's scalable default font, the dark style, keyboard and gamepad navigation.
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    io.Fonts->AddFontDefaultVector();
    // Game names aren't all Latin: Windows' own UI font fills in what the default font lacks.
    wchar_t windows[MAX_PATH];
    GetWindowsDirectoryW(windows, MAX_PATH);
    const fs::path fallback_font = fs::path(windows) / "Fonts" / "segoeui.ttf";
    std::error_code ec;
    if (fs::exists(fallback_font, ec)) {
        ImFontConfig merge;
        merge.MergeMode = true;
        io.Fonts->AddFontFromFileTTF(utf8(fallback_font).c_str(), 0.0f, &merge);
    }
    ImGui::StyleColorsDark();
    ImGui::GetStyle().ScaleAllSizes(scale);
    ImGui::GetStyle().FontScaleDpi = scale;
    ImGui_ImplWin32_Init(g_hwnd);
    ImGui_ImplDX11_Init(g_device, g_context);

    start_scan();
    bool occluded = false;
    for (bool done = false; !done;) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) done = true;
        }
        if (done) break;
        if (occluded && g_swapchain->Present(0, DXGI_PRESENT_TEST) == DXGI_STATUS_OCCLUDED) {
            Sleep(50);
            continue;
        }
        if (g_resize_width && g_resize_height) {
            if (g_target) g_target->Release(), g_target = nullptr;
            g_swapchain->ResizeBuffers(0, g_resize_width, g_resize_height, DXGI_FORMAT_UNKNOWN, 0);
            g_resize_width = g_resize_height = 0;
            create_target();
        }
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        draw(payload_version);
        ImGui::Render();
        const float clear[4] = {0.06f, 0.06f, 0.06f, 1.0f};
        g_context->OMSetRenderTargets(1, &g_target, nullptr);
        g_context->ClearRenderTargetView(g_target, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        occluded = g_swapchain->Present(1, 0) == DXGI_STATUS_OCCLUDED;
    }
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    return 0;
}
