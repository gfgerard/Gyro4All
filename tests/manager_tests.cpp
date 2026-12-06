// Gyro4All Manager's game finding and install logic (src/manager/manager_core.cpp) on a temporary folder tree: the
// stores' file formats, which exe is the game's, install / base settings / remove, and the report's path scrubbing.
// Run by profile_tests.cpp's main.
#include "manager_core.hpp"

#include <cstdio>
#include <fstream>

using namespace gyro4all::manager;

namespace {

int g_checks = 0, g_failed = 0;

#define CHECK(cond)                                                                \
    do {                                                                           \
        ++g_checks;                                                                \
        if (!(cond)) {                                                             \
            ++g_failed;                                                            \
            std::printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
        }                                                                          \
    } while (0)

void write(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

std::string read(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void test_store_files() {
    const std::string acf = "\"AppState\"\n{\n\t\"appid\"\t\"123\"\n\t\"name\"\t\"Some \\\"Game\\\"\"\n\t\"installdir\"\t\"SomeGame\"\n"
                            "\t\"UserConfig\"\n\t{\n\t\t\"language\"\t\"english\"\n\t}\n}\n";
    CHECK(vdf_values(acf, "name") == std::vector<std::string>{"Some \"Game\""});
    CHECK(vdf_values(acf, "installdir") == std::vector<std::string>{"SomeGame"});
    CHECK(vdf_values(acf, "UserConfig").empty());  // a block, not a value
    CHECK(vdf_values("\"0\" { \"path\" \"C:\\\\Steam\" } \"1\" { \"path\" \"D:\\\\Lib\" }", "path") ==
          (std::vector<std::string>{"C:\\Steam", "D:\\Lib"}));
    std::string value;
    CHECK(json_string("{ \"DisplayName\": \"Caf\\u00e9\", \"InstallLocation\" : \"D:\\\\Epic\\\\Game\" }", "InstallLocation", value) &&
          value == "D:\\Epic\\Game");
    CHECK(json_string("{ \"DisplayName\": \"Caf\\u00e9\" }", "DisplayName", value) && value == "Caf\xC3\xA9");
    CHECK(!json_string("{ \"DisplayName\": 5 }", "DisplayName", value));
}

void test_pick_exe(const fs::path& root) {
    // Unreal: the small launcher at the root loses to the Shipping exe; redistributables and crash tools never win.
    const fs::path unreal = root / "Unreal";
    write(unreal / "Game.exe", std::string(100, 'x'));
    write(unreal / "Game" / "Binaries" / "Win64" / "Game-Win64-Shipping.exe", std::string(50, 'x'));
    write(unreal / "Engine" / "Binaries" / "Win64" / "CrashReportClient.exe", std::string(5000, 'x'));
    write(unreal / "_CommonRedist" / "vcredist_x64.exe", std::string(9000, 'x'));
    CHECK(pick_exe(unreal, {}).filename() == "Game-Win64-Shipping.exe");
    // A shipped profile names the exe, whatever else is there.
    write(unreal / "bin" / "re8.exe", "x");
    CHECK(pick_exe(unreal, {"RE8"}).filename() == "re8.exe");
    fs::remove_all(unreal / "bin");
    // Unity: the exe with its _Data folder, not the bigger crash handler; anti-cheat is reported.
    const fs::path unity = root / "Unity";
    write(unity / "Neon White.exe", "x");
    write(unity / "Neon White_Data" / "app.info", "x");
    write(unity / "UnityCrashHandler64.exe", std::string(5000, 'x'));
    write(unity / "EasyAntiCheat" / "Settings.json", "{}");
    std::string anti_cheat;
    CHECK(pick_exe(unity, {}, &anti_cheat).filename() == "Neon White.exe");
    CHECK(anti_cheat == "EasyAntiCheat");
    // Anything else: the largest exe that isn't a tool. No exe: nothing.
    const fs::path other = root / "Other";
    write(other / "small.exe", "x");
    write(other / "bin" / "big.exe", std::string(500, 'x'));
    write(other / "unins000.exe", std::string(5000, 'x'));
    CHECK(pick_exe(other, {}).filename() == "big.exe");
    // ... unless a smaller one is named like the game; an anti-cheat's own exe is reported too.
    write(other / "bin" / "othergame_r.exe", "x");
    write(other / "EAAntiCheat.Installer.exe", std::string(900, 'x'));
    anti_cheat.clear();
    CHECK(pick_exe(other, {}, &anti_cheat, "Other Game").filename() == "othergame_r.exe");
    CHECK(anti_cheat == "EAAntiCheat.Installer.exe");
    fs::create_directories(root / "Empty");
    CHECK(pick_exe(root / "Empty", {}).empty());
}

void test_install(const fs::path& root) {
    Paths paths{root / "manager"};
    const fs::path payload = paths.payload(false);
    write(payload / "winmm.dll", std::string("MZ\0\0", 4) + "Gyro4All 9.8.7 in %s");
    write(payload / "Gyro4All" / "gyrolib.dll", "lib");
    write(payload / "Gyro4All" / "profiles" / "Game-Win64-Shipping.ini", "[Gyro4All]\n");
    CHECK(our_version(payload / "winmm.dll") == "9.8.7");
    write(payload / "Gyro4All" / "readme" / "docs" / "GAMES.md",
          "| Game | Status | Engine | Arch | What to know |\n|---|---|---|---|---|\n"
          "| Some Game\xE2\x84\xA2 | \xE2\x9C\x85 Works, **with [REFramework](https://example.com/x)** | RE Engine | x64 | Install in `bin\\x64`, next to `re8.exe`. |\n"
          "| Later Game | Dunia 2 | x64 | 2014 | |\n");
    const Catalog known = catalog(paths);
    CHECK(known.profiles == std::vector<std::string>{"Game-Win64-Shipping"});
    CHECK(known.tested.size() == 1 && known.tested[0].name == "Some Game" && known.tested[0].exe == "re8.exe");
    CHECK(known.tested[0].status == "Works, with REFramework" && known.tested[0].notes == "Install in bin\\x64, next to re8.exe.");
    CHECK(known.exe_stems() == (std::vector<std::string>{"Game-Win64-Shipping", "re8"}));
    Game listed{"SOME GAME", "Steam", root, root / "x.exe"};
    describe(listed, known);
    CHECK(listed.tested == "Works, with REFramework - RE Engine" && !listed.has_profile);

    Game game{"Game", "Added", root / "Unreal", root / "Unreal" / "Game" / "Binaries" / "Win64" / "Game-Win64-Shipping.exe"};
    const fs::path dir = game.exe.parent_path();
    describe(game, known);
    CHECK(game.engine == "Unreal" && game.has_profile && game.tested.empty() && game.proxy.empty());

    // Another mod's winmm.dll is never overwritten: Gyro4All goes in as version.dll.
    write(dir / "winmm.dll", "someone else's");
    write(paths.base() / "gyrolib.ini", "base");
    CHECK(install(game, paths).empty());
    CHECK(game.proxy == "version.dll" && game.version == "9.8.7" && game.foreign_winmm);
    CHECK(read(dir / "winmm.dll") == "someone else's");
    CHECK(read(dir / "Gyro4All" / "gyrolib.ini") == "base");
    CHECK(!install(game, paths, "winmm.dll").empty());

    // An update keeps the game's own settings; "apply" replaces them; the game's settings can become the base.
    write(dir / "Gyro4All" / "gyrolib.ini", "mine");
    write(dir / "Gyro4All" / "Gyro4All.ini", "[Gyro4All]\n");
    CHECK(install(game, paths).empty() && read(dir / "Gyro4All" / "gyrolib.ini") == "mine");
    CHECK(save_base_from(game, paths).empty() && read(paths.base() / "gyrolib.ini") == "mine");
    write(dir / "Gyro4All" / "gyrolib.ini", "changed");
    CHECK(apply_base(game, paths).empty() && read(dir / "Gyro4All" / "gyrolib.ini") == "mine");

    // Switching the name leaves one proxy of ours.
    fs::remove(dir / "winmm.dll");
    refresh_state(game);
    CHECK(install(game, paths, "winmm.dll").empty() && game.proxy == "winmm.dll" && !fs::exists(dir / "version.dll"));

    // The log's last verdict, and a report without the user's folder name.
    write(dir / "Gyro4All" / "Gyro4All.log", "[00:00:01.000] camera: old\r\n[00:00:02.000] camera: confirmed in C:\\Users\\Someone\\x\r\n");
    CHECK(last_log_line(game, "camera: ") == "camera: confirmed in C:\\Users\\Someone\\x");
    CHECK(scrub("at c:\\users\\someone\\x and C:\\Users\\Someone", "C:\\Users\\Someone") == "at %USERPROFILE%\\x and %USERPROFILE%");
    CHECK(issue_url(game).find("title=Support%20for%20game%3A%20Game&body=") != std::string::npos);
    fs::path zip;
    CHECK(make_report(game, paths, zip).empty() && fs::file_size(zip) > 0);

    // Removing keeps the settings on request, and never touches another mod's DLL.
    write(dir / "version.dll", "someone else's");
    CHECK(remove(game, true).empty() && game.proxy.empty() && fs::exists(dir / "Gyro4All" / "gyrolib.ini"));
    CHECK(fs::exists(dir / "version.dll") && !fs::exists(dir / "winmm.dll"));
    CHECK(remove(game, false).empty() && !fs::exists(dir / "Gyro4All"));

    // Anti-cheat: refused.
    game.anti_cheat = "EasyAntiCheat";
    CHECK(!install(game, paths).empty() && !fs::exists(dir / "Gyro4All"));
}

}  // namespace

void run_manager_tests(int& checks, int& failed) {
    const fs::path root = fs::temp_directory_path() / "gyro4all_manager_tests";
    fs::remove_all(root);
    test_store_files();
    test_pick_exe(root);
    test_install(root);
    fs::remove_all(root);
    checks += g_checks;
    failed += g_failed;
}
