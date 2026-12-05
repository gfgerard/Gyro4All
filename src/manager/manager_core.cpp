#include "manager_core.hpp"

#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <set>

namespace gyro4all::manager {
namespace {

constexpr const char* kProxies[] = {"winmm.dll", "version.dll"};
constexpr const char* kSettingsFiles[] = {"Gyro4All.ini", "gyrolib.ini"};
// Folders that never hold the game's exe (and are large): not walked.
constexpr const char* kSkipDirs[] = {"content", "paks", "movies", "_commonredist", "commonredist", "redist",
                                     "redistributables", "directx", "dotnet", "prerequisites", "extras", "__installer",
                                     "streamingassets", "localization", "shaders", "saved", "logs"};
constexpr const char* kAntiCheatDirs[] = {"easyanticheat", "easyanticheat_eos", "battleye", "anticheat", "eaanticheat"};
// Exes that are tools, not the game.
constexpr const char* kToolWords[] = {"unins", "crash", "setup", "redist", "launcher", "helper", "cef", "webview",
                                      "install", "dxsetup", "vc_", "prereq", "dotnet", "touchup", "cleanup",
                                      "activation", "anticheat", "battleye", "subprocess", "start_protected_game"};

std::string lower(std::string text) {
    for (char& c : text)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return text;
}

// Letters and digits only, lower case: a store's "BioShock(TM) Remastered" is the list's "BioShock Remastered".
std::string plain(const std::string& text) {
    std::string out;
    for (const char c : lower(text))
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) out += c;
    return out;
}

bool ends_with(const std::string& text, const char* tail) {
    const size_t n = std::strlen(tail);
    return text.size() >= n && text.compare(text.size() - n, n, tail) == 0;
}

template <size_t N>
bool one_of(const std::string& name, const char* const (&list)[N]) {
    return std::any_of(std::begin(list), std::end(list), [&](const char* item) { return name == item; });
}

std::string read_file(const fs::path& path, uintmax_t limit = 64u << 20) {
    std::error_code ec;
    if (fs::file_size(path, ec) > limit || ec) return {};
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

std::string env(const wchar_t* name) {
    wchar_t buffer[MAX_PATH];
    const DWORD n = GetEnvironmentVariableW(name, buffer, MAX_PATH);
    return n > 0 && n < MAX_PATH ? utf8(fs::path(buffer)) : std::string();
}

std::string reg_string(HKEY key, const wchar_t* subkey, const wchar_t* value) {
    wchar_t buffer[1024];
    DWORD size = sizeof(buffer);
    if (RegGetValueW(key, subkey, value, RRF_RT_REG_SZ, nullptr, buffer, &size) != ERROR_SUCCESS) return {};
    return utf8(fs::path(buffer));
}

bool pe_x86(const fs::path& exe) {
    std::ifstream in(exe, std::ios::binary);
    uint32_t pe = 0;
    uint16_t machine = 0;
    in.seekg(0x3C).read(reinterpret_cast<char*>(&pe), 4);
    in.seekg(std::streamoff(pe) + 4).read(reinterpret_cast<char*>(&machine), 2);
    return in && machine == 0x14C;
}

// What to tell the user when Windows refuses a copy or a delete.
std::string file_error(const std::error_code& code, const fs::path& dir) {
    if (code.value() == ERROR_ACCESS_DENIED)
        return "Windows refused to change " + utf8(dir) +
               ". Close the game, or start the manager as administrator (right-click > Run as administrator), and try again.";
    if (code.value() == ERROR_SHARING_VIOLATION || code.value() == ERROR_LOCK_VIOLATION)
        return "A file in " + utf8(dir) + " is in use. Close the game and try again.";
    return "Could not change the files in " + utf8(dir) + " (Windows error " + std::to_string(code.value()) + ").";
}

struct Candidate {
    fs::path path;
    int rank = 0;
    uintmax_t size = 0;
};

// hints: the game's name and folder as plain(); an exe named like one of them (yakuzakiwami2_r.exe for "Yakuza Kiwami 2")
// beats a bigger exe beside it (a mod manager).
void walk(const fs::path& dir, int depth, const std::set<std::string>& stems, const std::vector<std::string>& hints,
          Candidate& best, std::string* anti_cheat) {
    std::error_code ec;
    for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
         it.increment(ec)) {
        const fs::path& path = it->path();
        const std::string name = lower(utf8(path.filename()));
        std::error_code ignored;
        if (it->is_directory(ignored)) {
            if (one_of(name, kAntiCheatDirs)) {
                if (anti_cheat) *anti_cheat = utf8(path.filename());
            } else if (depth < 6 && !one_of(name, kSkipDirs) && !ends_with(name, "_data")) {
                walk(path, depth + 1, stems, hints, best, anti_cheat);
            }
            continue;
        }
        if (!ends_with(name, ".exe")) continue;
        if (anti_cheat && (name == "start_protected_game.exe" || ends_with(name, "_be.exe") || name.find("anticheat") != std::string::npos))
            *anti_cheat = utf8(path.filename());
        const std::string stem = name.substr(0, name.size() - 4), letters = plain(stem);
        int rank = 1;
        if (stems.count(stem)) rank = 5;
        else if (ends_with(name, "-shipping.exe")) rank = 4;
        else if (fs::is_directory(dir / (utf8(path.stem()) + "_Data"), ignored)) rank = 3;
        else if (std::any_of(std::begin(kToolWords), std::end(kToolWords),
                             [&](const char* word) { return name.find(word) != std::string::npos; }))
            continue;
        else if (letters.size() >= 4 && std::any_of(hints.begin(), hints.end(), [&](const std::string& hint) {
                     return hint.find(letters) != std::string::npos || (hint.size() >= 4 && letters.find(hint) != std::string::npos);
                 }))
            rank = 2;
        const uintmax_t size = it->file_size(ignored);
        if (rank > best.rank || (rank == best.rank && size > best.size)) best = {path, rank, size};
    }
}

// Anti-cheat folders sit at the game's root, above an exe the user picked by hand.
std::string anti_cheat_above(const fs::path& exe) {
    fs::path dir = exe.parent_path();
    for (int level = 0; level < 4 && dir.has_relative_path(); ++level, dir = dir.parent_path())
        for (const char* name : kAntiCheatDirs) {
            std::error_code ec;
            if (fs::is_directory(dir / name, ec)) return name;
        }
    return {};
}

bool inside(const fs::path& path, const fs::path& dir) {
    const std::string p = lower(utf8(path.lexically_normal())), d = lower(utf8(dir.lexically_normal()));
    return p.size() > d.size() && p.compare(0, d.size(), d) == 0 && (p[d.size()] == '\\' || d.back() == '\\');
}

void add_game(std::vector<Game>& games, const Catalog& known, std::string name, const char* store, const fs::path& dir,
              const std::string& launch = {}, const char* anti_cheat = "") {
    std::error_code ec;
    if (name.empty() || !fs::is_directory(dir, ec)) return;
    for (const Game& game : games)
        if (lower(utf8(game.install_dir)) == lower(utf8(dir))) return;
    Game game{std::move(name), store, dir};
    game.exe = pick_exe(dir, known.exe_stems(), &game.anti_cheat, game.name);
    if (game.exe.empty()) return;
    if (*anti_cheat) game.anti_cheat = anti_cheat;
    game.launch = launch;
    describe(game, known);
    games.push_back(std::move(game));
}

// Valve's online games: VAC leaves no file to find.
// shortcut: a fixed list of Steam app ids (CS2, Dota 2, TF2, Deadlock), extend when another VAC game is reported
constexpr const char* kVacApps[] = {"730", "570", "440", "1422450"};

void scan_steam(std::vector<Game>& games, const Catalog& known) {
    const std::string steam = reg_string(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath");
    if (steam.empty()) return;
    std::vector<std::string> libraries = vdf_values(read_file(from_utf8(steam) / "steamapps" / "libraryfolders.vdf"), "path");
    libraries.push_back(steam);
    std::set<std::string> seen;
    for (const std::string& library : libraries) {
        const fs::path apps = from_utf8(library) / "steamapps";
        if (!seen.insert(lower(utf8(apps.lexically_normal()))).second) continue;
        std::error_code ec;
        for (fs::directory_iterator it(apps, ec), end; !ec && it != end; it.increment(ec)) {
            const std::string file = lower(utf8(it->path().filename()));
            if (file.rfind("appmanifest_", 0) != 0 || !ends_with(file, ".acf")) continue;
            const std::string text = read_file(it->path());
            const auto name = vdf_values(text, "name"), dir = vdf_values(text, "installdir"), app = vdf_values(text, "appid");
            if (name.empty() || dir.empty()) continue;
            // Steam's own runtimes and redistributables are listed like games.
            if (name[0].rfind("Proton", 0) == 0 || name[0].rfind("Steam", 0) == 0) continue;
            // Through Steam, as its own Play button does: many games restart themselves that way anyway.
            add_game(games, known, name[0], "Steam", apps / "common" / from_utf8(dir[0]),
                     app.empty() ? std::string() : "steam://rungameid/" + app[0],
                     !app.empty() && one_of(app[0], kVacApps) ? "VAC, an online game" : "");
        }
    }
}

void scan_epic(std::vector<Game>& games, const Catalog& known) {
    const std::string data = env(L"ProgramData");
    if (data.empty()) return;
    std::error_code ec;
    for (fs::directory_iterator it(from_utf8(data) / "Epic" / "EpicGamesLauncher" / "Data" / "Manifests", ec), end;
         !ec && it != end; it.increment(ec)) {
        if (lower(utf8(it->path().extension())) != ".item") continue;
        const std::string text = read_file(it->path());
        std::string name, dir, app;
        if (json_string(text, "DisplayName", name) && json_string(text, "InstallLocation", dir))
            add_game(games, known, name, "Epic", from_utf8(dir),
                     json_string(text, "AppName", app) ? "com.epicgames.launcher://apps/" + app + "?action=launch&silent=true"
                                                       : std::string());
    }
}

void scan_gog(std::vector<Game>& games, const Catalog& known) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\GOG.com\\Games", 0, KEY_READ | KEY_WOW64_32KEY, &key) != ERROR_SUCCESS)
        return;
    wchar_t id[256];
    for (DWORD index = 0;; ++index) {
        DWORD size = 256;
        if (RegEnumKeyExW(key, index, id, &size, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
        if (!reg_string(key, id, L"dependsOn").empty()) continue;  // a DLC of another entry
        add_game(games, known, reg_string(key, id, L"gameName"), "GOG", from_utf8(reg_string(key, id, L"path")));
    }
    RegCloseKey(key);
}

std::string run_tar(const fs::path& zip, const fs::path& from) {
    wchar_t system[MAX_PATH];
    GetSystemDirectoryW(system, MAX_PATH);
    std::wstring command = L"\"" + std::wstring(system) + L"\\tar.exe\" -a -c -f \"" + zip.wstring() + L"\" -C \"" +
                           from.wstring() + L"\" .";
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process))
        return "Windows' tar.exe did not start";
    WaitForSingleObject(process.hProcess, 60000);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return code == 0 ? std::string() : "Windows' tar.exe failed";
}

std::string url_encode(const std::string& text) {
    std::string out;
    for (const unsigned char c : text) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.') {
            out += char(c);
        } else {
            constexpr char hex[] = "0123456789ABCDEF";
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

}  // namespace

std::string utf8(const fs::path& path) {
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

fs::path from_utf8(const std::string& text) { return fs::path(std::u8string(text.begin(), text.end())); }

std::vector<std::string> vdf_values(const std::string& text, const std::string& key) {
    std::vector<std::string> values;
    std::string previous;
    bool have_previous = false;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '{' || text[i] == '}') have_previous = false;  // a key that opens a block has no value
        if (text[i] != '"') continue;
        std::string token;
        for (++i; i < text.size() && text[i] != '"'; ++i) {
            if (text[i] == '\\' && i + 1 < text.size()) ++i;
            token += text[i];
        }
        if (have_previous && _stricmp(previous.c_str(), key.c_str()) == 0) values.push_back(token);
        previous = token;
        have_previous = !have_previous;
    }
    return values;
}

bool json_string(const std::string& text, const std::string& key, std::string& value) {
    const std::string quoted = "\"" + key + "\"";
    const auto skip_space = [&](size_t i) {
        while (i < text.size() && std::strchr(" \t\r\n", text[i])) ++i;
        return i;
    };
    for (size_t at = text.find(quoted); at != std::string::npos; at = text.find(quoted, at + 1)) {
        size_t i = skip_space(at + quoted.size());
        if (i >= text.size() || text[i] != ':') continue;
        i = skip_space(i + 1);
        if (i >= text.size() || text[i] != '"') continue;
        std::string out;
        for (++i; i < text.size() && text[i] != '"'; ++i) {
            if (text[i] != '\\' || i + 1 >= text.size()) {
                out += text[i];
                continue;
            }
            const char escape = text[++i];
            if (escape == 'u' && i + 4 < text.size()) {
                // shortcut: \uXXXX of the basic plane only (surrogate pairs come out as two odd characters), upgrade
                // when a store writes names that way
                const unsigned code = unsigned(std::strtoul(text.substr(i + 1, 4).c_str(), nullptr, 16));
                i += 4;
                if (code < 0x80) out += char(code);
                else if (code < 0x800) (out += char(0xC0 | (code >> 6))) += char(0x80 | (code & 0x3F));
                else ((out += char(0xE0 | (code >> 12))) += char(0x80 | ((code >> 6) & 0x3F))) += char(0x80 | (code & 0x3F));
            } else {
                out += escape == 'n' ? '\n' : escape == 't' ? '\t' : escape;
            }
        }
        value = out;
        return true;
    }
    return false;
}

std::string our_version(const fs::path& dll) {
    const std::string data = read_file(dll);
    for (const char* name : {"Gyro4All ", "GyroUE "}) {
        for (size_t at = data.find(name); at != std::string::npos; at = data.find(name, at + 1)) {
            const size_t start = at + std::strlen(name);
            size_t i = start;
            int dots = 0;
            for (; i < data.size() && ((data[i] >= '0' && data[i] <= '9') || data[i] == '.'); ++i) dots += data[i] == '.';
            if (dots == 2 && data.compare(i, 4, " in ") == 0) return data.substr(start, i - start);
        }
    }
    return {};
}

fs::path pick_exe(const fs::path& install_dir, const std::vector<std::string>& known_stems, std::string* anti_cheat,
                  const std::string& name_hint) {
    std::set<std::string> stems;
    for (const std::string& stem : known_stems) stems.insert(lower(stem));
    Candidate best;
    walk(install_dir, 0, stems, {plain(name_hint), plain(utf8(install_dir.filename()))}, best, anti_cheat);
    return best.path;
}

std::vector<Tested> tested_games(const std::string& games_md) {
    // A table cell as plain text: no code or bold marks, a link's text without its target, no emoji (the window's
    // fonts have none).
    const auto clean = [](const std::string& cell) {
        std::string out;
        for (size_t i = 0; i < cell.size(); ++i) {
            const unsigned char c = static_cast<unsigned char>(cell[i]);
            if (c == '`' || c == '*' || c == '[') continue;
            if (c == ']' && i + 1 < cell.size() && cell[i + 1] == '(') {
                i = std::min(cell.find(')', i), cell.size() - 1);
                continue;
            }
            if (c >= 0xE2) {  // U+2000 and up: 3 or 4 bytes
                i += c >= 0xF0 ? 3 : 2;
                continue;
            }
            out += cell[i];
        }
        const size_t first = out.find_first_not_of(' '), last = out.find_last_not_of(' ');
        return first == std::string::npos ? std::string() : out.substr(first, last - first + 1);
    };
    std::vector<Tested> rows;
    for (size_t start = 0; start < games_md.size();) {
        size_t end = games_md.find('\n', start);
        if (end == std::string::npos) end = games_md.size();
        const std::string line = games_md.substr(start, end - start);
        start = end + 1;
        if (line.rfind("| ", 0) != 0 || line.find("\xE2\x9C\x85") == std::string::npos) continue;  // a row with the check mark
        std::vector<std::string> cells;
        for (size_t at = 1; at < line.size();) {
            size_t bar = line.find('|', at);
            if (bar == std::string::npos) bar = line.size();
            cells.push_back(line.substr(at, bar - at));
            at = bar + 1;
        }
        if (cells.size() < 5) continue;
        Tested row{clean(cells[0]), clean(cells[1]), clean(cells[2]), clean(cells[4])};
        for (size_t tick = cells[4].find('`'); tick != std::string::npos; tick = cells[4].find('`', tick + 1)) {
            const size_t close = cells[4].find('`', tick + 1);
            if (close == std::string::npos) break;
            const std::string code = cells[4].substr(tick + 1, close - tick - 1);
            if (ends_with(lower(code), ".exe") && code.find_first_of("\\/<*") == std::string::npos) {
                row.exe = code;
                break;
            }
            tick = close;
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

std::vector<std::string> Catalog::exe_stems() const {
    std::vector<std::string> stems = profiles;
    for (const Tested& row : tested)
        if (!row.exe.empty()) stems.push_back(row.exe.substr(0, row.exe.size() - 4));
    return stems;
}

Catalog catalog(const Paths& paths) {
    Catalog known;
    std::set<std::string> stems;
    for (const bool x86 : {false, true}) {
        std::error_code ec;
        for (fs::directory_iterator it(paths.payload(x86) / "Gyro4All" / "profiles", ec), end; !ec && it != end; it.increment(ec))
            if (lower(utf8(it->path().extension())) == ".ini") stems.insert(utf8(it->path().stem()));
        if (known.tested.empty())
            known.tested = tested_games(read_file(paths.payload(x86) / "Gyro4All" / "readme" / "docs" / "GAMES.md"));
    }
    known.profiles.assign(stems.begin(), stems.end());
    return known;
}

void describe(Game& game, const Catalog& known) {
    const fs::path dir = game.exe.parent_path();
    const std::string name = lower(utf8(game.exe.filename())), stem = lower(utf8(game.exe.stem()));
    std::error_code ec;
    game.x86 = pe_x86(game.exe);
    game.engine = ends_with(name, "-shipping.exe") ? "Unreal"
                  : fs::exists(dir / "UnityPlayer.dll", ec) || fs::is_directory(dir / (utf8(game.exe.stem()) + "_Data"), ec) ? "Unity"
                  : "";
    game.has_profile = std::any_of(known.profiles.begin(), known.profiles.end(),
                                   [&](const std::string& profile) { return lower(profile) == stem; });
    game.tested.clear();
    game.notes.clear();
    for (const Tested& row : known.tested)
        if (plain(row.name) == plain(game.name) || (!row.exe.empty() && lower(row.exe) == name)) {
            game.tested = row.status + " - " + row.engine;
            game.notes = row.notes;
            break;
        }
    refresh_state(game);
}

void refresh_state(Game& game) {
    game.proxy.clear();
    game.version.clear();
    game.foreign_winmm = game.foreign_version = false;
    for (const char* name : kProxies) {
        const fs::path dll = game.exe.parent_path() / name;
        std::error_code ec;
        if (!fs::exists(dll, ec)) continue;
        const std::string version = our_version(dll);
        if (version.empty()) (std::strcmp(name, "winmm.dll") == 0 ? game.foreign_winmm : game.foreign_version) = true;
        else if (game.proxy.empty()) game.proxy = name, game.version = version;
    }
}

std::vector<Game> scan(const Paths& paths) {
    const Catalog known = catalog(paths);
    std::vector<Game> games;
    scan_steam(games, known);
    scan_epic(games, known);
    scan_gog(games, known);
    std::ifstream added(paths.added());
    for (std::string line; std::getline(added, line);) {
        const fs::path exe = from_utf8(line);
        std::error_code ec;
        if (line.empty() || !fs::is_regular_file(exe, ec)) continue;
        auto game = std::find_if(games.begin(), games.end(), [&](const Game& g) { return inside(exe, g.install_dir); });
        if (game == games.end()) {
            games.push_back({utf8(exe.stem()), "Added", exe.parent_path()});
            game = games.end() - 1;
            game->anti_cheat = anti_cheat_above(exe);
        }
        game->exe = exe;
        describe(*game, known);
    }
    std::sort(games.begin(), games.end(), [](const Game& a, const Game& b) { return lower(a.name) < lower(b.name); });
    return games;
}

void add_exe(const Paths& paths, const fs::path& exe) {
    std::ofstream(paths.added(), std::ios::app) << utf8(exe) << "\n";
}

fs::path mod_dir(const Game& game) {
    const fs::path local = game.exe.parent_path() / "Gyro4All";
    std::error_code ec;
    if (fs::exists(local / "Gyro4All.ini", ec) || fs::exists(local / "Gyro4All.log", ec)) return local;
    const fs::path fallback = from_utf8(env(L"LOCALAPPDATA")) / "Gyro4All" / game.exe.stem();
    return fs::exists(fallback / "Gyro4All.log", ec) ? fallback : local;
}

std::string install(Game& game, const Paths& paths, const std::string& wanted) {
    if (!game.anti_cheat.empty())
        return "Not installed: this game ships anti-cheat (" + game.anti_cheat +
               "). Gyro4All is for offline single-player games without anti-cheat only.";
    const fs::path payload = paths.payload(game.x86);
    std::error_code ec;
    if (!fs::exists(payload / "winmm.dll", ec))
        return game.x86 ? "This is a 32-bit game and this manager has no 32-bit Gyro4All (its payload\\x86 folder is "
                          "missing). Download the full manager zip from the releases page."
                        : "The manager's payload\\x64 folder is missing. Extract the whole manager zip and start "
                          "Gyro4AllManager.exe from there.";
    refresh_state(game);
    std::string proxy = !wanted.empty() ? wanted : !game.proxy.empty() ? game.proxy : game.foreign_winmm ? "version.dll" : "winmm.dll";
    if (proxy == "winmm.dll" ? game.foreign_winmm : game.foreign_version)
        return "Another mod already uses " + proxy + " in this game's folder. Choose " +
               (proxy == "winmm.dll" ? "version.dll" : "winmm.dll") + " under \"Installed as\" and install again.";
    const fs::path dir = game.exe.parent_path();
    try {
        for (const char* name : kProxies)
            if (proxy != name && !our_version(dir / name).empty()) fs::remove(dir / name);
        fs::copy(payload / "Gyro4All", dir / "Gyro4All", fs::copy_options::recursive | fs::copy_options::overwrite_existing);
        // The user's base settings, only where the game has none of its own yet.
        for (const char* ini : kSettingsFiles)
            if (fs::exists(paths.base() / ini) && !fs::exists(mod_dir(game) / ini))
                fs::copy_file(paths.base() / ini, dir / "Gyro4All" / ini);
        // Last: a proxy without its folder would start a half-installed mod.
        fs::copy_file(payload / "winmm.dll", dir / proxy, fs::copy_options::overwrite_existing);
    } catch (const fs::filesystem_error& error) {
        refresh_state(game);
        return file_error(error.code(), dir);
    }
    refresh_state(game);
    return {};
}

std::string remove(Game& game, bool keep_settings) {
    const fs::path dir = game.exe.parent_path();
    try {
        for (const char* name : kProxies)
            if (!our_version(dir / name).empty()) fs::remove(dir / name);
        if (!keep_settings) fs::remove_all(dir / "Gyro4All");
    } catch (const fs::filesystem_error& error) {
        refresh_state(game);
        return file_error(error.code(), dir);
    }
    refresh_state(game);
    return {};
}

std::string save_base_from(const Game& game, const Paths& paths) {
    const fs::path from = mod_dir(game);
    int copied = 0;
    try {
        fs::create_directories(paths.base());
        for (const char* ini : kSettingsFiles)
            if (fs::exists(from / ini)) {
                fs::copy_file(from / ini, paths.base() / ini, fs::copy_options::overwrite_existing);
                ++copied;
            }
    } catch (const fs::filesystem_error& error) {
        return file_error(error.code(), paths.base());
    }
    return copied ? std::string()
                  : "This game has no settings yet. Install Gyro4All, start the game once (the settings are created "
                    "on the first run), set it up with F10, then try again.";
}

std::string apply_base(const Game& game, const Paths& paths) {
    if (game.proxy.empty()) return "Install Gyro4All in this game first.";
    const fs::path to = mod_dir(game);
    int copied = 0;
    try {
        fs::create_directories(to);
        for (const char* ini : kSettingsFiles)
            if (fs::exists(paths.base() / ini)) {
                fs::copy_file(paths.base() / ini, to / ini, fs::copy_options::overwrite_existing);
                ++copied;
            }
    } catch (const fs::filesystem_error& error) {
        return file_error(error.code(), to);
    }
    return copied ? std::string()
                  : "There are no base settings yet. Set up one game with F10, then press \"Use this game's settings "
                    "as the base\".";
}

std::string last_log_line(const Game& game, const std::string& what) {
    const std::string text = read_file(mod_dir(game) / "Gyro4All.log");
    const size_t at = text.rfind(what);
    if (at == std::string::npos) return {};
    size_t end = text.find_first_of("\r\n", at);
    if (end == std::string::npos) end = text.size();
    return text.substr(at, end - at);
}

std::string scrub(const std::string& text, const std::string& user_profile) {
    if (user_profile.empty()) return text;
    const std::string haystack = lower(text), needle = lower(user_profile);
    std::string out;
    size_t from = 0;
    for (size_t at = haystack.find(needle); at != std::string::npos; at = haystack.find(needle, from)) {
        out.append(text, from, at - from).append("%USERPROFILE%");
        from = at + needle.size();
    }
    return out.append(text, from, std::string::npos);
}

std::string make_report(const Game& game, const Paths& paths, fs::path& zip) {
    const fs::path dir = mod_dir(game);
    std::error_code ec;
    if (!fs::exists(dir / "Gyro4All.log", ec))
        return "There is no Gyro4All.log for this game yet. Install Gyro4All, play for a minute (turn the camera with "
               "the stick and with the gyro), quit, then report.";
    const std::string stem = utf8(game.exe.stem()), user = env(L"USERPROFILE");
    const fs::path stage = paths.reports() / from_utf8(stem);
    zip = paths.reports() / from_utf8(stem + "-report.zip");
    try {
        fs::remove_all(stage);
        fs::remove(zip);
        fs::create_directories(stage / "profiles");
        const auto copy = [&](const fs::path& from, const fs::path& to) {
            std::ofstream(to, std::ios::binary) << scrub(read_file(from), user);
        };
        for (const fs::directory_entry& entry : fs::directory_iterator(dir)) {
            const std::string extension = lower(utf8(entry.path().extension()));
            if (entry.is_regular_file() && (extension == ".ini" || extension == ".log" || extension == ".csv" || extension == ".txt"))
                copy(entry.path(), stage / entry.path().filename());
        }
        // The game's own profile and what the probe suggested for it (<stem>.ini, <stem>.suggested.ini).
        for (fs::directory_iterator it(dir / "profiles", ec), end; !ec && it != end; it.increment(ec))
            if (lower(utf8(it->path().filename())).rfind(lower(stem) + ".", 0) == 0)
                copy(it->path(), stage / "profiles" / it->path().filename());
    } catch (const fs::filesystem_error& error) {
        return file_error(error.code(), paths.reports());
    }
    const std::string failed = run_tar(zip, stage);
    if (!failed.empty()) return failed + ". The report's files are in " + utf8(stage) + ": zip that folder yourself.";
    fs::remove_all(stage, ec);
    return {};
}

std::string issue_url(const Game& game) {
    const std::string user = env(L"USERPROFILE");
    const auto line = [&](const char* what) {
        const std::string found = scrub(last_log_line(game, what), user);
        return found.empty() ? std::string("(not in the log)") : found.substr(0, 300);
    };
    const std::string body =
        "**Game:** " + game.name + " (" + game.store + ")\n"
        "**Exe:** " + utf8(game.exe.filename()) + (game.x86 ? " (32-bit)" : " (64-bit)") + "\n"
        "**Gyro4All:** " + (game.version.empty() ? "not installed" : game.version + " as " + game.proxy) + "\n"
        "**Engine:** " + line("engine: ") + "\n"
        "**Camera:** " + line("camera: ") + "\n"
        "**Controller and connection (USB / Bluetooth, Steam Input on or off):** \n\n"
        "**What happens:** \n\n"
        "> Attach the report zip made by Gyro4All Manager (drag it into this box).\n";
    return "https://github.com/gfgerard/Gyro4All/issues/new?template=game_support.md&title=" +
           url_encode("Support for game: " + game.name) + "&body=" + url_encode(body);
}

}  // namespace gyro4all::manager
