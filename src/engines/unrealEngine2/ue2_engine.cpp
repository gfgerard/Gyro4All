// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// Unreal Engine 2 / 2.5, 32-bit: BioShock Remastered first (Irrational's Vengeance fork; Steam, Build\Final\BioshockHD.exe,
// MODLOG 2026-11-26). A UE2 game keeps its compiled script packages (Core.u, Engine.u, ...) beside the exe (System\ in
// classic UE2) or, cooked, in BakedScripts\<platform>\ (Vengeance: BakedScripts\pc\Core.U).
//
// The view: the local player's controller's Actor.Rotation, an int32 rotator (65536 units per turn; pitch positive up,
// stored 0..65535; yaw unwrapped), as in UE3: the camera follows it (BioShock, write-tested: pitch and yaw). Everything is
// found at run time, nothing per build (the same steps as tools/unrealEngine2/ue2tool.py):
// - GObjects: a TArray<UObject*> whose first objects hold their own index (BioShock +0x4): the one Core.dll exports in
//   modular builds (Postal 2), else found in the exe's writable sections (BioShock). FName::Names likewise.
// - UObject's Class: the field where the class Class points to itself (BioShock +0x30).
// - Names: FName::Names, a TArray<FNameEntry*> indexed by the FName's index; the Name field and the entry's text offset
//   and width are found together, where the class Class's name reads "Class" and other objects' names read as
//   identifiers (BioShock: Name +0x28, wide text at entry +0x10).
// - Outer: the field through which Core.Object.Matrix's planes reach the struct Matrix (BioShock +0x1C).
// - UProperty's offset field: the one holding FMatrix's plane offsets (0, 0x10, 0x20, 0x30) (BioShock +0x74).
// - Then by name: Player.Actor, Actor.Rotation, Controller.Pawn, Actor.Level, LevelInfo.Pauser,
//   PlayerController.ViewTarget; optional LevelInfo.bPlayersOnly (UBoolProperty's bitmask field: where Actor's bools
//   sharing an offset hold distinct single bits), Controller.FovAngle and PlayerController.DefaultFOV.
// - The local player: the live Viewport (WindowsViewport, a Player) whose Actor is set.
// Each frame: Viewport.Actor (the controller); a gameplay view while it has a pawn and looks through it (ViewTarget is
// the pawn or the controller), paused while LevelInfo.Pauser is set (BioShock's pause menu, and while the game window
// is in the background) or bPlayersOnly is on. If any of this isn't found, the gyro goes to the game as right-stick input
// (the core's blind stick fallback). The game may clamp Rotation's pitch: PitchStop learns where it stops.
// Zoom compensation: the displayed horizontal FOV is Controller.FovAngle (BioShock: 75, 50 zoomed), the unzoomed
// reference [Unreal2] ZoomReferenceFOV= or the generic [Gyro4All] ZoomReferenceFOV=, else PlayerController.DefaultFOV;
// both convert to vertical with the game window's client aspect.
#include "unreal2.hpp"

#include "engine.hpp"
#include "fov.hpp"
#include "log.hpp"
#include "mem.hpp"
#include "pitch_stop.hpp"
#include "settings.hpp"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <format>
#include <string>
#include <unordered_map>
#include <vector>

namespace gyro4all::unreal2 {
namespace {

constexpr uintptr_t kPtr = sizeof(uintptr_t);  // TArray: data, then int32 num and max
constexpr double kUnitsPerDegree = 65536.0 / 360.0;
constexpr ULONGLONG kRetryMs = 2000, kGiveUpMs = 60000;

std::wstring g_scripts;  // detect(): the script package found, relative to the exe's folder (for the log)

bool file_exists(const std::wstring& path) {
    const DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

// Core.u beside the exe, or in BakedScripts\<platform>\. Returns its path relative to the exe's folder.
std::wstring find_scripts(const std::wstring& exe_path) {
    const std::wstring dir = exe_path.substr(0, exe_path.find_last_of(L"\\/"));
    if (file_exists(dir + L"\\Core.u")) return L"Core.u";
    WIN32_FIND_DATAW sub{};
    HANDLE subs = FindFirstFileW((dir + L"\\BakedScripts\\*").c_str(), &sub);
    if (subs == INVALID_HANDLE_VALUE) return {};
    std::wstring found;
    do {
        if ((sub.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && sub.cFileName[0] != L'.' &&
            file_exists(dir + L"\\BakedScripts\\" + sub.cFileName + L"\\Core.u"))
            found = std::wstring(L"BakedScripts\\") + sub.cFileName + L"\\Core.u";
    } while (found.empty() && FindNextFileW(subs, &sub));
    FindClose(subs);
    return found;
}

// ------------------------------------------------------------------ reflection

uintptr_t g_objects = 0;  // address of GObjects (TArray<UObject*>)
uintptr_t g_index = 0, g_class = 0, g_name = 0, g_outer = 0;  // UObject fields
uintptr_t g_names = 0;       // address of FName::Names (TArray<FNameEntry*>)
uintptr_t g_name_text = 0;   // the text's offset in a name entry
bool g_name_wide = true;     // TCHAR text (UE2 is a UNICODE build) or ANSI
uintptr_t g_prop_offset = 0; // UProperty field holding the property's offset in its struct
uintptr_t g_super_field = 0; // UStruct.SuperField
uintptr_t g_bool_mask = 0;   // UBoolProperty's bitmask field

struct Offsets {
    uint32_t player_actor = 0, rotation = 0, pawn = 0, level = 0, pauser = 0, view_target = 0;
    uint32_t fov_angle = 0, default_fov = 0;  // zoom compensation, optional
} g_off;
struct Bool {
    uint32_t offset = 0, mask = 0;
} g_players_only;

struct TArray {
    uintptr_t data = 0;
    int32_t num = 0, max = 0;
};

bool read_array(uintptr_t at, TArray& a) {
    a.data = mem::rdp(at);
    return a.data && mem::rd(at + kPtr, a.num) && mem::rd(at + kPtr + 4, a.max);
}

int32_t object_count() {
    int32_t n = 0;
    return mem::rd(g_objects + kPtr, n) ? n : 0;
}

uintptr_t object_at(int32_t i) {
    const uintptr_t data = mem::rdp(g_objects);
    return data ? mem::rdp(data + uintptr_t(i) * kPtr) : 0;
}

// A name entry's text through the table at names ("" if unreadable). Non-ASCII characters read as '?'.
std::string name_text(uintptr_t names, uintptr_t text_at, bool wide, int32_t value) {
    TArray a;
    if (!read_array(names, a) || value < 0 || value >= a.num) return {};
    const uintptr_t entry = mem::rdp(a.data + uintptr_t(value) * kPtr);
    if (!entry) return {};
    std::string out;
    if (wide) {
        wchar_t text[64] = {};
        if (!mem::guarded_copy(text, entry + text_at, sizeof text - sizeof(wchar_t))) return {};
        for (size_t i = 0; i < 63 && text[i]; ++i) out += text[i] < 0x80 ? char(text[i]) : '?';
    } else {
        char text[64] = {};
        if (!mem::guarded_copy(text, entry + text_at, sizeof text - 1)) return {};
        out.assign(text, strnlen(text, sizeof text - 1));
    }
    return out;
}

std::string fname(int32_t value) { return name_text(g_names, g_name_text, g_name_wide, value); }

std::string name_of(uintptr_t object) {
    int32_t value = 0;
    return object && mem::rd(object + g_name, value) ? fname(value) : std::string{};
}

uintptr_t class_of(uintptr_t object) { return mem::rdp(object + g_class); }
uintptr_t outer_of(uintptr_t object) { return mem::rdp(object + g_outer); }

bool identifier(const std::string& text) {
    if (text.empty()) return false;
    for (char c : text)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-')) return false;
    return true;
}

// Where to look for one of Core's global TArrays: first the array Core.dll exports (modular UE2 builds, e.g. Postal 2:
// Core.dll, Engine.dll, ... beside a small launcher exe), then the game modules' writable sections (monolithic builds,
// e.g. BioShock Remastered, whose exe exports nothing). The candidate still has to pass the same shape checks.
std::vector<mem::Range> array_sites(const char* core_export) {
    std::vector<mem::Range> sites;
    if (const HMODULE core = GetModuleHandleW(L"Core.dll"))
        if (const FARPROC p = GetProcAddress(core, core_export)) {
            const auto a = reinterpret_cast<uintptr_t>(p);
            sites.push_back({a, a + kPtr + 8});
        }
    for (const mem::Range& r : mem::writable_sections()) sites.push_back(r);
    return sites;
}

constexpr const char* kExportObjects = "?GObjObjects@UObject@@0V?$TArray@PAVUObject@@@@A";
constexpr const char* kExportNames = "?Names@FName@@0V?$TArray@PAUFNameEntry@@@@A";

// GObjects by shape: plausible counts, and the first objects hold their own index at one small offset.
bool find_objects() {
    for (const mem::Range& r : array_sites(kExportObjects)) {
        for (uintptr_t a = (r.begin + kPtr - 1) & ~(kPtr - 1); a + kPtr + 8 <= r.end; a += kPtr) {
            TArray t;
            if (!read_array(a, t) || t.num < 5000 || t.num > 5000000 || t.max < t.num || t.max > t.num * 4) continue;
            for (uintptr_t f = 4; f < 0x40; f += 4) {
                int good = 0;
                for (int32_t i = 1; i <= 16; ++i) {
                    int32_t index = -1;
                    const uintptr_t o = mem::rdp(t.data + uintptr_t(i) * kPtr);
                    if (o && mem::rd(o + f, index) && index == i) ++good;
                }
                if (good >= 14) {
                    g_objects = a, g_index = f;
                    return true;
                }
            }
        }
    }
    return false;
}

// UObject's Class field: the class Class points to itself there, and the first objects' classes are objects whose class
// is that one.
bool find_class_field() {
    const int32_t n = std::min(object_count(), 4096);
    for (uintptr_t f = 4; f < 0x80; f += 4) {
        if (f == g_index) continue;
        uintptr_t class_class = 0;
        for (int32_t i = 0; i < n && !class_class; ++i)
            if (const uintptr_t o = object_at(i); o && mem::rdp(o + f) == o) class_class = o;
        if (!class_class) continue;
        int good = 0;
        for (int32_t i = 0; i < 64; ++i) {
            const uintptr_t o = object_at(i);
            const uintptr_t c = o ? mem::rdp(o + f) : 0;
            good += c && mem::rdp(c + f) == class_class;
        }
        if (good >= 56) {
            g_class = f;
            return true;
        }
    }
    return false;
}

// FName::Names with UObject's Name field and the entry's text offset and width: where the class Class's name reads
// "Class" and at least 3/4 of the names of objects spread over GObjects read as identifiers.
bool find_names() {
    const int32_t n = object_count();
    uintptr_t class_class = 0;
    for (int32_t i = 0; i < n && i < 4096 && !class_class; ++i)
        if (const uintptr_t o = object_at(i); o && class_of(o) == o) class_class = o;
    if (!class_class) return false;
    std::vector<uintptr_t> samples;
    for (int32_t i = 0, step = n / 300 + 1; i < n; i += step)
        if (const uintptr_t o = object_at(i)) samples.push_back(o);
    for (const mem::Range& r : array_sites(kExportNames)) {
        for (uintptr_t a = (r.begin + kPtr - 1) & ~(kPtr - 1); a + kPtr + 8 <= r.end; a += kPtr) {
            TArray t;
            if (!read_array(a, t) || t.num < 1000 || t.num > 4000000 || t.max < t.num || t.max > t.num * 4) continue;
            for (uintptr_t nf = 4; nf < 0x60; nf += 4) {
                int32_t value = -1;
                if (nf == g_index || nf == g_class || !mem::rd(class_class + nf, value) || value < 0 || value >= t.num)
                    continue;
                for (uintptr_t text_at : {0x0C, 0x10, 0x08, 0x14, 0x04, 0x18}) {
                    for (bool wide : {true, false}) {
                        if (name_text(a, text_at, wide, value) != "Class") continue;
                        size_t good = 0;
                        for (uintptr_t o : samples) {
                            int32_t v = -1;
                            good += mem::rd(o + nf, v) && identifier(name_text(a, text_at, wide, v));
                        }
                        if (good * 4 >= samples.size() * 3) {
                            g_names = a, g_name = nf, g_name_text = text_at, g_name_wide = wide;
                            return true;
                        }
                    }
                }
            }
        }
    }
    static bool logged = false;
    if (!logged) {
        logged = true;
        log("ue2: name table not found (the class Class at %s, %zu sample objects)", mem::module_offset(class_class).c_str(),
            samples.size());
    }
    return false;
}

// UBoolProperty's bitmask field: where the given bools hold single bits, distinct among those sharing an offset (at
// least two must share one).
void find_bool_mask(const std::vector<uintptr_t>& bools) {
    std::vector<std::pair<int32_t, uintptr_t>> at;  // (offset, property)
    for (uintptr_t b : bools)
        if (int32_t offset = 0; mem::rd(b + g_prop_offset, offset)) at.push_back({offset, b});
    bool shared = false;
    for (size_t i = 0; i < at.size() && !shared; ++i)
        for (size_t j = i + 1; j < at.size() && !shared; ++j) shared = at[i].first == at[j].first;
    if (!shared) return;
    for (uintptr_t f = g_prop_offset + 4; f < 0x140 && !g_bool_mask; f += 4) {
        bool ok = true;
        std::vector<std::pair<int32_t, uint32_t>> seen;  // (offset, bits so far)
        for (const auto& [offset, b] : at) {
            uint32_t m = 0;
            ok = mem::rd(b + f, m) && m && !(m & (m - 1));
            if (!ok) break;
            auto it = std::find_if(seen.begin(), seen.end(), [&](const auto& s) { return s.first == offset; });
            if (it == seen.end()) seen.push_back({offset, m});
            else if (it->second & m) ok = false;
            else it->second |= m;
            if (!ok) break;
        }
        if (ok) g_bool_mask = f;
    }
}

// Outer, the property offset field, SuperField, the bool mask and the properties, in one pass over GObjects.
bool find_members() {
    struct Want {
        const char* owner;
        const char* name;
        uint32_t* out;
        bool needed;
    } wants[] = {{"Player", "Actor", &g_off.player_actor, true},
                 {"Actor", "Rotation", &g_off.rotation, true},
                 {"Controller", "Pawn", &g_off.pawn, true},
                 {"Actor", "Level", &g_off.level, true},
                 {"LevelInfo", "Pauser", &g_off.pauser, true},
                 {"PlayerController", "ViewTarget", &g_off.view_target, true},
                 {"Controller", "FovAngle", &g_off.fov_angle, false},
                 {"PlayerController", "DefaultFOV", &g_off.default_fov, false}};
    struct Prop {
        uintptr_t object;
        std::string cls, name;
    };
    std::vector<Prop> props;  // every property (its owner is read once Outer is known)
    std::unordered_map<uintptr_t, std::string> class_names;
    uintptr_t player_controller = 0;
    const int32_t n = object_count();
    for (int32_t i = 0; i < n; ++i) {
        const uintptr_t o = object_at(i);
        const uintptr_t c = o ? class_of(o) : 0;
        if (!c) continue;
        auto it = class_names.find(c);
        if (it == class_names.end()) it = class_names.emplace(c, name_of(c)).first;
        if (it->second.ends_with("Property")) props.push_back({o, it->second, name_of(o)});
        else if (!player_controller && it->second == "Class" && name_of(o) == "PlayerController") player_controller = o;
    }
    // Outer: where Core.Object.Matrix's planes reach the struct Matrix.
    uintptr_t planes[4] = {};
    std::vector<uintptr_t> plane_props;
    for (const Prop& p : props)
        if (p.cls == "StructProperty" && p.name.size() == 6 && p.name.ends_with("Plane") && std::strchr("XYZW", p.name[0]))
            plane_props.push_back(p.object);
    for (uintptr_t f = 4; f < 0x60 && !g_outer; f += 4) {
        if (f == g_index || f == g_class || f == g_name) continue;
        uintptr_t found[4] = {};
        for (uintptr_t o : plane_props)
            if (name_of(mem::rdp(o + f)) == "Matrix") found[std::strchr("XYZW", name_of(o)[0]) - "XYZW"] = o;
        if (found[0] && found[1] && found[2] && found[3]) {
            g_outer = f;
            std::copy(found, found + 4, planes);
        }
    }
    if (!g_outer) {
        log("ue2: UObject.Outer not found (Core.Object.Matrix's planes, %zu candidates)", plane_props.size());
        return false;
    }
    if (!planes[0]) {
        for (uintptr_t o : plane_props)
            if (name_of(outer_of(o)) == "Matrix") planes[std::strchr("XYZW", name_of(o)[0]) - "XYZW"] = o;
    }
    // UProperty's offset field: FMatrix's planes are at 0, 0x10, 0x20, 0x30.
    for (uintptr_t field = 0x20; field < 0x100 && !g_prop_offset && planes[3]; field += 4) {
        bool all = true;
        for (int k = 0; k < 4 && all; ++k) {
            int32_t v = -1;
            all = planes[k] && mem::rd(planes[k] + field, v) && v == k * 0x10;
        }
        if (all) g_prop_offset = field;
    }
    if (!g_prop_offset) {
        log("ue2: UProperty's offset field not found (Core.Object.Matrix's planes)");
        return false;
    }
    // UStruct.SuperField: the field through which the class PlayerController reaches Controller.
    for (uintptr_t f = 4; f < 0x100 && player_controller && !g_super_field; f += 4)
        if (name_of(mem::rdp(player_controller + f)) == "Controller") g_super_field = f;
    std::vector<uintptr_t> actor_bools;
    uintptr_t players_only = 0;
    for (const Prop& p : props) {
        const std::string owner = name_of(outer_of(p.object));
        for (const Want& w : wants)
            if (p.name == w.name && owner == w.owner && !*w.out) {
                int32_t v = 0;
                if (mem::rd(p.object + g_prop_offset, v) && v > 0) *w.out = uint32_t(v);
            }
        if (p.cls != "BoolProperty") continue;
        if (owner == "Actor") actor_bools.push_back(p.object);
        else if (owner == "LevelInfo" && p.name == "bPlayersOnly") players_only = p.object;
    }
    for (const Want& w : wants)
        if (!*w.out && w.needed) {
            log("ue2: property %s.%s not found", w.owner, w.name);
            return false;
        }
    // Optional: without it, bPlayersOnly freezes aren't seen.
    if (!g_bool_mask) find_bool_mask(actor_bools);
    int32_t offset = 0;
    uint32_t mask = 0;
    if (players_only && g_bool_mask && mem::rd(players_only + g_prop_offset, offset) && offset > 0 &&
        mem::rd(players_only + g_bool_mask, mask) && mask && !(mask & (mask - 1)))
        g_players_only = {uint32_t(offset), mask};
    else
        log("ue2: LevelInfo.bPlayersOnly not found: no pause detection through it");
    return true;
}

// The live Viewport (a Player) whose Actor is set: the local player. 0 if none yet.
uintptr_t find_viewport() {
    const int32_t n = object_count();
    std::unordered_map<uintptr_t, bool> is_viewport;  // class -> derives from Viewport
    for (int32_t i = 0; i < n; ++i) {
        const uintptr_t o = object_at(i);
        const uintptr_t c = o ? class_of(o) : 0;
        if (!c) continue;
        auto it = is_viewport.find(c);
        if (it == is_viewport.end()) {
            bool v = false;
            for (uintptr_t s = c; s && !v && g_super_field; s = mem::rdp(s + g_super_field)) v = name_of(s) == "Viewport";
            it = is_viewport.emplace(c, v).first;
        }
        if (it->second && mem::rdp(o + g_off.player_actor)) return o;
    }
    return 0;
}

// ------------------------------------------------------------------ the engine

enum class Stage { Waiting, Ready, Failed };

class Unreal2Engine final : public Engine {
public:
    const char* name() const override { return "Unreal2"; }

    bool detect(const std::wstring& exe_path) const override {
        g_scripts = find_scripts(exe_path);
        return !g_scripts.empty();
    }

    // Classic UE2's OpenGL render device (Postal 2: System\OpenGLDrv.dll) imports no GL or swap function: it gets
    // gdi32's SwapBuffers through Core.dll's GetProcAddress (appGetDllExport), and Core.dll loads it. Core.dll hooked like
    // the exe gives the settings panel its swaps and sees the render device load. The D3D8 device (D3DDrv.dll) has no
    // panel.
    std::wstring module_prefix(const std::wstring& /*exe_stem*/) const override { return L"Core.dll|OpenGLDrv.dll"; }

    void configure() override {
        log("ue2: script packages at %s", narrow(g_scripts).c_str());
        load_zoom_reference();
        // StickFallback=0 (the core's): with no camera hook the gyro turns nothing, which the log and status say.
        stick_fallback_ = settings::get(L"StickFallback", 1) != 0;
    }

    void settings_changed() override { load_zoom_reference(); }

    // The unzoomed horizontal FOV for zoom compensation: the player's own (the settings panel's) [Gyro4All]
    // ZoomReferenceFOV= wins, else the profile's [Unreal2] one; 0 reads PlayerController.DefaultFOV. At start and on save.
    void load_zoom_reference() {
        double fov = fov::reference_setting();
        if (fov == 0) fov = std::atof(settings::profile_string(L"Unreal2", L"ZoomReferenceFOV", L"0").c_str());
        if (!fov::is_valid(fov)) fov = 0;
        if (fov != zoom_reference_fov_)
            log("ue2: zoom reference FOV %.1f degrees ([Unreal2]/[Gyro4All] ZoomReferenceFOV%s)", fov,
                fov > 0 ? "" : ": 0, PlayerController.DefaultFOV");
        zoom_reference_fov_ = fov;
    }

    std::vector<ViewInfo> views() const override { return {{1, "Default", 0, true}}; }

    EngineFrame read_frame() override {
        EngineFrame f;
        if (stage_ == Stage::Waiting) resolve();
        if (stage_ == Stage::Failed) {
            f.no_camera = true;
            f.in_game = true;
            f.view_id = 1;
            f.target = stick_fallback_ ? "no camera hook (gyro as right stick)" : "no camera hook (StickFallback=0)";
            return f;
        }
        if (stage_ != Stage::Ready || !viewport()) return f;
        const uintptr_t pc = mem::rdp(viewport_ + g_off.player_actor);
        if (pc != pc_) {
            pc_ = pc;
            acc_pitch_ = acc_yaw_ = 0;
            pitch_stop_.reset();  // another controller (a level load): its limits are learnt again
            log("ue2: player controller %s", pc ? (name_of(class_of(pc)) + " " + name_of(pc)).c_str() : "none");
        }
        if (!pc) return f;
        const uintptr_t level = mem::rdp(pc + g_off.level);
        const bool paused = (level && mem::rdp(level + g_off.pauser)) || level_bool(level, g_players_only);
        const uintptr_t pawn = mem::rdp(pc + g_off.pawn), target = mem::rdp(pc + g_off.view_target);
        if (pawn != pawn_) {
            pawn_ = pawn;
            pawn_name_ = pawn ? name_of(class_of(pawn)) : std::string{};
        }
        const bool own_view = pawn && (!target || target == pawn || target == pc);
        if (own_view != own_view_) {
            own_view_ = own_view;
            log("ue2: %s", own_view ? "the view is the player's"
                                    : std::format("the view is {}'s (not the player's)", target ? name_of(class_of(target)) : "no one").c_str());
        }
        f.in_game = true;
        f.paused = paused;
        f.view_id = own_view ? 1 : 0;
        f.target = pawn ? pawn_name_ : "no pawn";
        if (f.view_id) {
            ZoomFov zoom;
            if (zoom_fov(pc, zoom.current_vertical, zoom.reference_vertical)) f.zoom_fov = zoom;
        }
        return f;
    }

    void limit_turn(double& pitch, double& /*yaw*/) override {
        int32_t r[3] = {};
        if (stage_ != Stage::Ready || !pc_ || !mem::rd(pc_ + g_off.rotation, r)) return;
        pitch_stop_.trim(int16_t(r[0] & 0xFFFF) / kUnitsPerDegree, pitch);
    }

    // Gyro degrees (pitch up, yaw right) to rotator units, the fractions kept for the next frame.
    bool apply(double pitch, double yaw) override {
        int32_t r[3] = {};
        if (stage_ != Stage::Ready || !pc_ || !mem::rd(pc_ + g_off.rotation, r)) return false;
        acc_pitch_ += pitch * kUnitsPerDegree;
        acc_yaw_ += yaw * kUnitsPerDegree;
        const int32_t dp = int32_t(acc_pitch_), dy = int32_t(acc_yaw_);
        acc_pitch_ -= dp;
        acc_yaw_ -= dy;
        if (!dp && !dy) return true;
        r[0] = (r[0] + dp) & 0xFFFF;  // the game keeps pitch in 0..65535
        r[1] += dy;
        return mem::guarded_store(pc_ + g_off.rotation, r, sizeof(int32_t) * 2);
    }

    bool view_angles(double& pitch, double& yaw, uintptr_t& camera) override {
        int32_t r[3] = {};
        if (stage_ != Stage::Ready || !pc_ || !mem::rd(pc_ + g_off.rotation, r)) return false;
        pitch = int16_t(r[0] & 0xFFFF) / kUnitsPerDegree;
        yaw = r[1] / kUnitsPerDegree;
        camera = pc_;
        return true;
    }

    bool sees_menus() const override { return stage_ != Stage::Failed; }

    std::string status_scene() const override {
        if (stage_ == Stage::Failed)
            return stick_fallback_ ? "ue2: no camera hook, gyro as right stick" : "ue2: no camera hook, gyro off (StickFallback=0)";
        if (stage_ != Stage::Ready) return "ue2: looking for the engine";
        int32_t r[3] = {};
        if (!pc_ || !mem::rd(pc_ + g_off.rotation, r)) return "ue2: no player controller";
        return std::format("ue2: {} rotation pitch {:.1f} yaw {:.1f}", pawn_ ? pawn_name_ : "no pawn",
                           int16_t(r[0] & 0xFFFF) / kUnitsPerDegree, r[1] / kUnitsPerDegree);
    }

private:
    // Every kRetryMs until found (the objects appear as the game loads), the stick fallback after kGiveUpMs.
    void resolve() {
        const ULONGLONG now = GetTickCount64();
        if (!first_try_) first_try_ = now;
        if (last_try_ && now - last_try_ < kRetryMs) return;
        last_try_ = now;
        const auto start = std::chrono::steady_clock::now();
        const bool ok = (g_objects || find_objects()) && (g_class || find_class_field()) && (g_names || find_names()) &&
                        find_members();
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        if (ok) {
            stage_ = Stage::Ready;
            log("ue2: GObjects at %s (%d objects), UObject Index +0x%x Outer +0x%x Name +0x%x Class +0x%x, names at %s "
                "(%s text +0x%x), property offset field +0x%x, SuperField +0x%x, bool mask +0x%x, %.0f ms",
                mem::module_offset(g_objects).c_str(), object_count(), unsigned(g_index), unsigned(g_outer),
                unsigned(g_name), unsigned(g_class), mem::module_offset(g_names).c_str(), g_name_wide ? "wide" : "ANSI",
                unsigned(g_name_text), unsigned(g_prop_offset), unsigned(g_super_field), unsigned(g_bool_mask), ms);
            log("ue2: Player.Actor +0x%x, Actor.Rotation +0x%x, Controller.Pawn +0x%x, Actor.Level +0x%x, LevelInfo.Pauser "
                "+0x%x, bPlayersOnly +0x%x/0x%x, PlayerController.ViewTarget +0x%x",
                g_off.player_actor, g_off.rotation, g_off.pawn, g_off.level, g_off.pauser, g_players_only.offset,
                g_players_only.mask, g_off.view_target);
            log("ue2: zoom compensation %s: Controller.FovAngle +0x%x, PlayerController.DefaultFOV +0x%x",
                g_off.fov_angle ? "available" : "not available (no Controller.FovAngle)", g_off.fov_angle,
                g_off.default_fov);
        } else if (now - first_try_ > kGiveUpMs) {
            stage_ = Stage::Failed;
            log("ue2: engine not found (GObjects %s, names %s, property offset field %s): %s", g_objects ? "found" : "missing",
                g_names ? "found" : "missing", g_prop_offset ? "found" : "missing",
                stick_fallback_ ? "the gyro goes to the game as right-stick input" : "the gyro turns nothing (StickFallback=0)");
        }
    }

    // The local player's Viewport, looked for again (every kRetryMs) while there is none or it is gone.
    bool viewport() {
        if (viewport_ && class_of(viewport_) == viewport_class_) return true;
        const ULONGLONG now = GetTickCount64();
        if (viewport_at_ && now - viewport_at_ < kRetryMs) return false;
        viewport_at_ = now;
        viewport_ = find_viewport();
        viewport_class_ = viewport_ ? class_of(viewport_) : 0;
        if (viewport_) log("ue2: local player %s %s", name_of(viewport_class_).c_str(), mem::module_offset(viewport_).c_str());
        return viewport_ != 0;
    }

    // The displayed FOV (Controller.FovAngle) and the unzoomed reference, both vertical degrees for GyroLib. False: the
    // properties weren't found in this game or the values aren't plausible (bypasses this update).
    bool zoom_fov(uintptr_t pc, double& current_vertical, double& reference_vertical) const {
        float current = 0;
        if (!g_off.fov_angle || !mem::rd(pc + g_off.fov_angle, current)) return false;
        float reference = float(zoom_reference_fov_);
        if (!fov::is_valid(reference) && (!g_off.default_fov || !mem::rd(pc + g_off.default_fov, reference))) return false;
        const double aspect = fov::game_window_aspect();
        current_vertical = fov::vertical_from_horizontal(current, aspect);
        reference_vertical = fov::vertical_from_horizontal(reference, aspect);
        return fov::is_valid(current_vertical) && fov::is_valid(reference_vertical);
    }

    static bool level_bool(uintptr_t level, const Bool& b) {
        uint32_t word = 0;
        return level && b.mask && mem::rd(level + b.offset, word) && (word & b.mask);
    }

    Stage stage_ = Stage::Waiting;
    bool stick_fallback_ = true, own_view_ = false;
    double zoom_reference_fov_ = 0;  // [Unreal2] ZoomReferenceFOV=, horizontal degrees; 0 reads PlayerController.DefaultFOV
    ULONGLONG first_try_ = 0, last_try_ = 0, viewport_at_ = 0;
    uintptr_t viewport_ = 0, viewport_class_ = 0, pc_ = 0, pawn_ = 0;
    std::string pawn_name_;
    double acc_pitch_ = 0, acc_yaw_ = 0;
    PitchStop pitch_stop_{"ue2"};
};

}  // namespace

Engine& engine() {
    static Unreal2Engine instance;
    return instance;
}

}  // namespace gyro4all::unreal2
