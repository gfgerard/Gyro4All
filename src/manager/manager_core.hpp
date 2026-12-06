#pragma once
// Gyro4AllManager.exe, the part with no window: finds the installed games (Steam, Epic, GOG, exes the user added),
// picks each game's exe folder, installs or removes Gyro4All there from the manager's own payload folder, keeps the
// user's base settings and packs a report for the project's issue tracker. Unit-tested (tests/manager_tests.cpp).
// Text is UTF-8 (what ImGui draws and what the stores' files hold); paths are std::filesystem paths.
#include <filesystem>
#include <string>
#include <vector>

namespace gyro4all::manager {

namespace fs = std::filesystem;

// The manager's own folder layout, all next to Gyro4AllManager.exe (portable: delete the folder to uninstall).
struct Paths {
    fs::path root;
    fs::path payload(bool x86) const { return root / "payload" / (x86 ? "x86" : "x64"); }  // winmm.dll + Gyro4All\ of a release zip
    fs::path base() const { return root / "base"; }          // the user's base Gyro4All.ini and gyrolib.ini
    fs::path reports() const { return root / "reports"; }    // report zips for the issue tracker
    fs::path added() const { return root / "games.txt"; }    // exes the user added by hand, one per line
};

struct Game {
    std::string name;
    std::string store;       // Steam, Epic, GOG, Added
    fs::path install_dir;
    fs::path exe;            // the game's exe: Gyro4All goes next to it
    bool x86 = false;
    std::string engine;      // Unreal, Unity or "" (a guess from the files; the mod detects the real one at start)
    bool has_profile = false;  // the payload ships profiles\<exe stem>.ini
    std::string tested;      // its row in the supported-games list: status and engine ("" when not listed)
    std::string notes;       // that row's "What to know"
    std::string anti_cheat;  // the anti-cheat found in the install folder, "" if none
    std::string launch;      // the store's own link that starts the game (Steam, Epic); "" = start the exe
    // What is installed next to the exe (refresh_state):
    std::string proxy;       // winmm.dll or version.dll when it is ours, "" when not installed
    std::string version;     // its version
    bool foreign_winmm = false, foreign_version = false;  // another mod's DLL under that name
};

std::string utf8(const fs::path& path);
fs::path from_utf8(const std::string& text);

// Parsers of the stores' files (no game access).
std::vector<std::string> vdf_values(const std::string& text, const std::string& key);  // Steam's "key" "value" pairs
bool json_string(const std::string& text, const std::string& key, std::string& value);  // "key": "value", first match

// The version in one of our proxy DLLs ("Gyro4All x.y.z in ", or GyroUE, the former name); "" for any other file.
std::string our_version(const fs::path& dll);

// What the payload knows about games: the shipped profiles (exe stems) and the supported-games list (docs/GAMES.md,
// shipped as Gyro4All\readme\docs\GAMES.md).
struct Tested {
    std::string name, status, engine, notes;
    std::string exe;  // the exe its notes name ("Install next to `re8.exe`"), "" if none
};
struct Catalog {
    std::vector<std::string> profiles;
    std::vector<Tested> tested;
    std::vector<std::string> exe_stems() const;  // every exe stem known to be a game's
};
Catalog catalog(const Paths& paths);
// The working (check-marked) rows of GAMES.md's table, markdown removed.
std::vector<Tested> tested_games(const std::string& games_md);

// The game's exe under install_dir: one named like a known game exe (a shipped profile, the supported-games list),
// else Unreal's *-Shipping.exe, else a Unity player, else one named like the game (name_hint: its name in the store),
// else the largest exe that isn't a tool. Empty when the folder has none. anti_cheat: what was seen on the way.
fs::path pick_exe(const fs::path& install_dir, const std::vector<std::string>& known_stems, std::string* anti_cheat = nullptr,
                  const std::string& name_hint = {});

// Fills exe-derived fields (x86, engine, has_profile, tested) and the install state.
void describe(Game& game, const Catalog& catalog);
void refresh_state(Game& game);
std::vector<Game> scan(const Paths& paths);
// Remembers an exe the user picked (games.txt); the next scan uses it for its game, or lists it as a new one.
void add_exe(const Paths& paths, const fs::path& exe);

// Where the mod keeps this game's settings, profiles and logs: Gyro4All\ next to the exe, or the mod's own fallback
// in %LOCALAPPDATA% when the game folder isn't writable.
fs::path mod_dir(const Game& game);

// Each returns "" on success, else a message for the user that says what to do.
// proxy: winmm.dll, version.dll, or "" for the name already in use (else winmm.dll, or version.dll when another
// mod owns winmm.dll).
std::string install(Game& game, const Paths& paths, const std::string& proxy = {});
std::string remove(Game& game, bool keep_settings);
// Base settings: copied into a game at install when it has none yet; apply_base overwrites on request.
std::string save_base_from(const Game& game, const Paths& paths);
std::string apply_base(const Game& game, const Paths& paths);

// The last line of the game's Gyro4All.log that contains `what` (e.g. "engine: ", "camera: "), without the time stamp.
std::string last_log_line(const Game& game, const std::string& what);

// Packs the game's settings, logs and own profile (no DLLs; the user's profile folder replaced by %USERPROFILE%) into
// reports\<exe stem>-report.zip. zip: the result.
std::string make_report(const Game& game, const Paths& paths, fs::path& zip);
// The new-issue page of the project, prefilled for this game. The user attaches the zip and submits it themself.
std::string issue_url(const Game& game);

// `text` with the user's profile folder replaced by %USERPROFILE% (reports and the issue text).
std::string scrub(const std::string& text, const std::string& user_profile);

}  // namespace gyro4all::manager
