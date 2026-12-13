// Far Cry 3 diagnostic build (dunia_diag.hpp). What it does, per situation ("state"):
//
// 1. Listeners: the game names its input listeners (CPawnInputListener, CVehicleInputListener...). Their vtables are
//    found by name and slots 1 (input event) and 3 (per-frame update) are swapped for counters: which ones run tells
//    the states apart, with the player's seat in a vehicle. Mounted weapon: the gyro's turn is also added to the angles
//    its update reads; free look (the pawn's flag): to the free-look angles (MODLOG 2026-12-13). Driving, ladders and the
//    map are only logged: no gyro is wanted there.
// 2. Reference: on foot, the view's direction is looked up in the camera object (a unit vector that follows the
//    integrator's yaw and pitch over several poses); from then on it gives the real view in every state.
// 3. Search: the floats of the objects reachable from the player (pointers followed from the input object, its pawn and
//    the active listeners) that follow the view's yaw or pitch through several poses.
// 4. Write test: each yaw found is moved by a few degrees once; the view follows only for a source. It is moved back.
// 5. Write watch: a source (else copies) is watched for a few seconds: the code that writes it and its callers.
// One beep: the reference was found. Two beeps: a state is finished.
#include "dunia_diag.hpp"

#include "log.hpp"
#include "mem.hpp"
#include "rtti.hpp"
#include "settings.hpp"
#include "writewatch.hpp"

#include <windows.h>

#include <hde32.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <utility>

namespace gyro4all::dunia::diag {

namespace {

constexpr double kDeg = 180 / 3.14159265358979323846;

constexpr const char* kNames[] = {"CPawnInputListener",
                                  "CMountedWeaponInputListener",
                                  "CMortarInputListener",
                                  "CVehicleInputListener",
                                  "CCameraThirdVehicleInputListener",
                                  "CCameraThirdInputListener",
                                  "CCameraPawnInputListener",
                                  "CCameraFreeInputListener",
                                  "CLadderInputListener",
                                  "CZiplineComponentInputListener",
                                  "CTakedownInputListener",
                                  "CBinocularInputListener",
                                  "CSWCameraInputListener",
                                  "CCameraOrbitalInputListener",
                                  "CKillCamInputListener",
                                  "CTabletInputListener",
                                  "CWorldMapInputListener"};
constexpr int kListeners = int(std::size(kNames));
constexpr int kPawn = 0, kMountedWeapon = 1, kVehicle = 3, kLadder = 8, kTablet = 15, kWorldMap = 16;

// The pawn's angles from the input object (dunia_engine.cpp's kLayout): link = [input+0xA4], C = [link+0x24]; A and B
// are C+0x4E0 and C+0x2D0, their angles at +0xA4.
constexpr uintptr_t kLink = 0xA4, kLinkCamera = 0x24, kAnglesA = 0x4E0 + 0xA4, kAnglesB = 0x2D0 + 0xA4;
// Free look: the same three angles at A+0x98 and B+0x98, turned by the pawn's update while bit 0 of C+0x184 is set.
// The stick's look rates are input+0x28 (pitch) and +0x2C (yaw); input+0x1F8 is 0 while the game takes no look input.
constexpr uintptr_t kFreeA = 0x4E0 + 0x98, kFreeB = 0x2D0 + 0x98, kFreeLook = 0x184, kRates = 0x28, kLookInput = 0x1F8;

// The bytes of arguments a __thiscall function pops, from its first return (decoded linearly); -1 if not found.
int popped(uintptr_t function) {
    int jumps = 0;
    for (uintptr_t at = function; at < function + 0x4000;) {
        uint8_t code[16] = {};
        if (!mem::guarded_copy(code, at, sizeof code)) return -1;
        hde32s hs;
        const unsigned n = hde32_disasm(code, &hs);
        if (!n || (hs.flags & F_ERROR) || hs.opcode == 0xCC) return -1;
        if (hs.opcode == 0xC3) return 0;
        if (hs.opcode == 0xC2) return hs.imm.imm16;
        if (hs.opcode == 0xE9 && at == function && ++jumps < 3) {  // a jump thunk
            function = at = at + n + hs.imm.imm32;
            continue;
        }
        at += n;
    }
    return -1;
}

bool in(const std::vector<mem::Range>& ranges, uintptr_t p) {
    for (const mem::Range& r : ranges)
        if (p >= r.begin && p < r.end) return true;
    return false;
}

// Four code pointers: a listener's vtable.
bool is_vtable(const std::vector<mem::Range>& code, uintptr_t at, uintptr_t (&slots)[4]) {
    if (!mem::guarded_copy(slots, at, sizeof slots)) return false;
    for (const uintptr_t s : slots)
        if (!in(code, s)) return false;
    return true;
}

// The vtable written near the code that names the class: mov dword [reg] or [reg+disp8], vtable; 0 if none.
uintptr_t vtable_near(const std::vector<mem::Range>& code, const std::vector<mem::Range>& data, uintptr_t ref,
                      uintptr_t (&slots)[4]) {
    uint8_t c[0x100] = {};
    if (!mem::guarded_copy(c, ref - 0x40, sizeof c)) return 0;
    for (size_t i = 0; i + 8 < sizeof c; ++i) {
        if (c[i] != 0xC7) continue;
        const uint8_t modrm = c[i + 1], rm = modrm & 7;
        size_t imm = 0;
        if (modrm < 8 && rm != 4 && rm != 5) imm = i + 2;
        if ((modrm & 0xF8) == 0x40 && rm != 4) imm = i + 3;
        if (!imm || imm + 4 > sizeof c) continue;
        uint32_t v = 0;
        std::memcpy(&v, c + imm, 4);
        if ((v & 3) == 0 && in(data, v) && is_vtable(code, v, slots)) return v;
    }
    return 0;
}

}  // namespace

std::vector<Listener> find_listeners(uintptr_t module) {
    const auto code = mem::code_sections(module), data = mem::readonly_sections(module);
    std::vector<Listener> out;
    for (const char* name : kNames) {
        Listener l;
        l.name = name;
        const size_t n = std::strlen(name) + 1;
        const std::vector<uint8_t> mask(std::max<size_t>(n, 4), 0xFF);
        uintptr_t slots[4] = {};
        for (const uintptr_t at : mem::find_pattern(data, reinterpret_cast<const uint8_t*>(name), mask.data(), n)) {
            if (at & 3) continue;
            if (is_vtable(code, at - sizeof slots, slots)) {
                l.vtable = at - sizeof slots;
                break;
            }
            for (const uintptr_t ref : mem::find_pattern(code, reinterpret_cast<const uint8_t*>(&at), mask.data(), 4))
                if ((l.vtable = vtable_near(code, data, ref, slots)) != 0) break;
            if (l.vtable) {
                l.by_constructor = true;
                break;
            }
        }
        if (l.vtable) {
            l.event = slots[1];
            l.update = slots[3];
            l.event_ret = popped(l.event);
            l.update_ret = popped(l.update);
        }
        out.push_back(l);
    }
    return out;
}

namespace {

Game g_game{};
uintptr_t g_module = 0;

// ---- 1. Listeners

// A kind of input event a listener got: the action's hash, its number of values, the last two and the largest ones.
struct Action {
    uint32_t hash = 0, count = 0, values = 0;
    float last[2] = {}, most[2] = {};
};
constexpr int kActions = 24;

struct Live {
    uintptr_t event = 0, update = 0;  // the game's own functions
    std::atomic<uintptr_t> self{0};
    std::atomic<ULONGLONG> updated{0};
    Action actions[kActions];  // written on the game's thread, read for the log only
};
Live g_live[kListeners];
std::atomic<ULONGLONG> g_mounted{0}, g_free{0};

// The player's seat, from the two functions the pawn's update asks itself (kSeatPattern): the pawn's vehicle, then its
// seat there, whose type is at +0x10.
enum Seat : int { kNoSeat, kDriver, kGunner, kPassenger };
using VehicleOf = uintptr_t(__cdecl*)(uintptr_t link);
using SeatOf = uintptr_t(__fastcall*)(uintptr_t vehicle, void* edx, uintptr_t link);
VehicleOf g_vehicle_of = nullptr;
SeatOf g_seat_of = nullptr;
std::atomic<int> g_seat{kNoSeat};

// push [r+A4]; call vehicle_of; mov ebx, eax; pop ecx; test ebx, ebx; je; push [r+A4]; mov ecx, ebx; call seat_of;
// test eax, eax; je; cmp [eax+10], 3; jne
constexpr int kSeatPattern[] = {0xFF, -1,   0xA4, 0,    0,    0,    0xE8, -1,   -1,   -1,   -1,   0x8B, 0xD8, 0x59, 0x85,
                                0xDB, 0x74, -1,   0xFF, -1,   0xA4, 0,    0,    0,    0x8B, 0xCB, 0xE8, -1,   -1,   -1,
                                -1,   0x85, 0xC0, 0x74, -1,   0x83, 0x78, 0x10, 0x03, 0x75};

void find_seat() {
    std::vector<uint8_t> bytes, mask;
    for (const int b : kSeatPattern) {
        bytes.push_back(uint8_t(b < 0 ? 0 : b));
        mask.push_back(b < 0 ? 0 : 0xFF);
    }
    const auto hits = mem::find_pattern(mem::code_sections(g_module), bytes.data(), mask.data(), bytes.size());
    if (hits.size() != 1) {
        log("fc3diag: the player's seat: %zu matches, not read", hits.size());
        return;
    }
    const auto target = [&](size_t call) { return hits[0] + call + 5 + mem::rdp(hits[0] + call + 1); };
    g_vehicle_of = reinterpret_cast<VehicleOf>(target(6));
    g_seat_of = reinterpret_cast<SeatOf>(target(26));
    log("fc3diag: the player's seat: read at %s", mem::module_offset(hits[0]).c_str());
}

void note_event(Live& l, uintptr_t event) {
    uint32_t e[8] = {};  // +0 the action's hash, +4 its values (floats), +0x1C their number
    if (!mem::guarded_copy(e, event, sizeof e)) return;
    for (Action& a : l.actions) {
        if (a.count && a.hash != e[0]) continue;
        a.hash = e[0];
        a.values = e[7];
        std::memcpy(a.last, e + 1, sizeof a.last);
        for (int i = 0; i < 2; ++i)
            if (std::isfinite(a.last[i]) && std::abs(a.last[i]) > std::abs(a.most[i])) a.most[i] = a.last[i];
        ++a.count;
        return;
    }
}

using Slot = uintptr_t(__fastcall*)(void* self, void* edx, uintptr_t a, uintptr_t b);  // __thiscall, pops 8

template <int I>
uintptr_t __fastcall on_event(void* self, void* edx, uintptr_t event, uintptr_t source) {
    g_live[I].self.store(reinterpret_cast<uintptr_t>(self), std::memory_order_relaxed);
    note_event(g_live[I], event);
    return reinterpret_cast<Slot>(g_live[I].event)(self, edx, event, source);
}

uintptr_t camera_c() {
    const uintptr_t input = g_game.input(), link = input ? mem::rdp(input + kLink) : 0;
    return link ? mem::rdp(link + kLinkCamera) : 0;
}

template <int I>
uintptr_t __fastcall on_update(void* self, void* edx, uintptr_t a, uintptr_t reset) {
    Live& l = g_live[I];
    l.self.store(reinterpret_cast<uintptr_t>(self), std::memory_order_relaxed);
    l.updated.store(GetTickCount64(), std::memory_order_relaxed);
    const auto recent = [](int i) {
        return GetTickCount64() - g_live[i].updated.load(std::memory_order_relaxed) < 300;
    };
    if constexpr (I == kPawn) {
        // Free look, which the pawn's update turns itself with the stick: the gyro's turn goes in before it.
        uint8_t flags = 0;
        if (const uintptr_t c = camera_c(); c && !uint8_t(reset) && !g_game.on_foot() && !recent(kMountedWeapon) &&
                                            !recent(kLadder) && g_seat.load(std::memory_order_relaxed) != kDriver &&
                                            mem::guarded_copy(&flags, c + kFreeLook, 1) && (flags & 1)) {
            g_free.store(GetTickCount64(), std::memory_order_release);
            g_game.turn(c + kFreeA);
        }
        const uintptr_t result = reinterpret_cast<Slot>(l.update)(self, edx, a, reset);
        if (const uintptr_t link = mem::rdp(reinterpret_cast<uintptr_t>(self) + kLink);
            link && !uint8_t(reset) && g_vehicle_of && g_seat_of) {
            const uintptr_t vehicle = g_vehicle_of(link), seat = vehicle ? g_seat_of(vehicle, nullptr, link) : 0;
            g_seat.store(seat ? int(mem::rdp(seat + 0x10)) & 3 : kNoSeat, std::memory_order_relaxed);
        }
        return result;
    }
    if constexpr (I == kMountedWeapon)
        if (!uint8_t(reset) && !g_game.on_foot())
            if (const uintptr_t c = camera_c()) {
                g_mounted.store(GetTickCount64(), std::memory_order_release);
                g_game.turn(c + kAnglesB);  // its update reads B's angles, adds the stick and writes them back
            }
    return reinterpret_cast<Slot>(l.update)(self, edx, a, reset);
}

template <int... I>
std::array<Slot, sizeof...(I)> event_hooks(std::integer_sequence<int, I...>) {
    return {&on_event<I>...};
}
template <int... I>
std::array<Slot, sizeof...(I)> update_hooks(std::integer_sequence<int, I...>) {
    return {&on_update<I>...};
}

std::string hex(uintptr_t at, size_t n) {
    std::string s;
    for (size_t i = 0; i < n; ++i) {
        uint8_t b = 0;
        char t[4] = "??";
        if (mem::guarded_copy(&b, at + i, 1)) std::snprintf(t, sizeof t, "%02X", b);
        s += t;
    }
    return s;
}

void hook_listeners() {
    const auto events = event_hooks(std::make_integer_sequence<int, kListeners>{});
    const auto updates = update_hooks(std::make_integer_sequence<int, kListeners>{});
    const auto found = find_listeners(g_module);
    for (int i = 0; i < kListeners; ++i) {
        const Listener& l = found[size_t(i)];
        if (!l.vtable) {
            log("fc3diag: listener %s not found", l.name);
            continue;
        }
        g_live[i].event = l.event;
        g_live[i].update = l.update;
        const bool e = l.event_ret == 8 && rtti::patch_slot(l.vtable, 1, reinterpret_cast<void*>(events[size_t(i)]));
        const bool u = l.update_ret == 8 && rtti::patch_slot(l.vtable, 3, reinterpret_cast<void*>(updates[size_t(i)]));
        log("fc3diag: listener %s: vtable %s (by %s), event %s pops %d %s, update %s pops %d %s", l.name,
            mem::module_offset(l.vtable).c_str(), l.by_constructor ? "constructor" : "name",
            mem::module_offset(l.event).c_str(), l.event_ret, e ? "hooked" : "not hooked",
            mem::module_offset(l.update).c_str(), l.update_ret, u ? "hooked" : "not hooked");
        log("fc3diag:   event code %s | update code %s", hex(l.event, 48).c_str(), hex(l.update, 48).c_str());
    }
}

// ---- The state: on foot or not, and the listeners updated in the last moments (a bit each)

using Key = uint32_t;
constexpr Key kOnFoot = 1u << 31, kLookOff = 1u << 30;
constexpr int kSeatShift = 20;

int seat_of(Key k) { return int(k >> kSeatShift) & 3; }

Key state() {
    Key k = g_game.on_foot() ? kOnFoot : 0;
    const ULONGLONG now = GetTickCount64();
    for (int i = 0; i < kListeners; ++i)
        if (now - g_live[i].updated.load(std::memory_order_relaxed) < 300) k |= 1u << i;
    if (k & (1u << kPawn)) k |= Key(g_seat.load(std::memory_order_relaxed)) << kSeatShift;
    uint8_t look = 1;
    if (const uintptr_t input = g_game.input(); (k & kOnFoot) && mem::guarded_copy(&look, input + kLookInput, 1) && !look)
        k |= kLookOff;
    return k;
}

std::string describe(Key k) {
    constexpr const char* kSeats[] = {"", "driver, ", "gunner, ", "passenger, "};
    std::string s = kSeats[seat_of(k)];
    s += k & kOnFoot ? "on foot:" : "not on foot:";
    if (k & kLookOff) s += " look input off";
    for (int i = 0; i < kListeners; ++i)
        if (k & (1u << i)) s += std::string(" ") + kNames[i];
    return s;
}

// On foot, whatever else listens, is one state; a passenger, whose view the on-foot integrator turns too, is another.
Key search_key(Key k) {
    const Key apart = kLookOff | (1u << kVehicle) | (3u << kSeatShift);
    return (k & kOnFoot) && !(k & apart) ? kOnFoot : k;
}

// Not while driving, on a ladder or in the map: no gyro is wanted there.
bool searched(Key k) {
    return k && seat_of(k) != kDriver && !(k & ((1u << kLadder) | (1u << kTablet) | (1u << kWorldMap)));
}

// ---- 2. The view's direction, degrees (yaw + left, pitch + up), from the camera object

struct View {
    double yaw = 0, pitch = 0;
};
constexpr int kCameraFloats = 0x240 / 4;

struct Direction {  // where the camera object keeps it: three floats, `stride` apart
    int at = -1, stride = 1;
    double azimuth = 0;  // atan2(y, x) - yaw
    double z = 1;        // the sign of sin(pitch)
} g_direction;

double wrap(double deg) { return std::remainder(deg, 360.0); }

bool direction_of(const float* f, int at, int stride, double& azimuth, double& elevation) {
    const double x = f[at], y = f[at + stride], z = f[at + 2 * stride], n = std::sqrt(x * x + y * y + z * z);
    if (!(std::abs(n - 1) < 0.01)) return false;
    azimuth = std::atan2(y, x) * kDeg;
    elevation = std::asin(std::clamp(z, -1.0, 1.0)) * kDeg;
    return true;
}

bool view(View& v) {
    float f[kCameraFloats];
    const uintptr_t camera = g_game.camera();
    double azimuth = 0, elevation = 0;
    if (g_direction.at < 0 || !camera || !mem::guarded_copy(f, camera, sizeof f) ||
        !direction_of(f, g_direction.at, g_direction.stride, azimuth, elevation))
        return false;
    v.yaw = wrap(azimuth - g_direction.azimuth);
    v.pitch = g_direction.z * elevation;
    return true;
}

struct Pose {
    double yaw = 0, pitch = 0;
    float camera[kCameraFloats] = {};
};
std::vector<Pose> g_poses;
int g_calibrations = 0;

bool foot_angles(double& yaw, double& pitch) {
    float a[3] = {};
    const uintptr_t c = camera_c();
    if (!c || !mem::guarded_copy(a, c + kAnglesB, sizeof a) || !std::isfinite(a[0]) || !std::isfinite(a[2])) return false;
    yaw = a[2] * kDeg;
    pitch = a[0] * kDeg;
    return true;
}

// The direction as the one place in the camera object that follows every pose.
bool find_direction() {
    for (const int stride : {1, 4})
        for (int at = 0; at + 2 * stride < kCameraFloats; ++at)
            for (const double z : {1.0, -1.0}) {
                double offset = 0;
                bool ok = true;
                for (size_t i = 0; ok && i < g_poses.size(); ++i) {
                    const Pose& p = g_poses[i];
                    double azimuth = 0, elevation = 0;
                    ok = direction_of(p.camera, at, stride, azimuth, elevation);
                    if (i == 0) offset = wrap(azimuth - p.yaw);
                    ok = ok && std::abs(z * elevation - p.pitch) < 2 && std::abs(wrap(azimuth - p.yaw - offset)) < 2;
                }
                if (ok) {
                    g_direction = {at, stride, offset, z};
                    return true;
                }
            }
    return false;
}

// On foot: a pose is kept when the view holds still and differs from the others; with enough of them the direction is
// looked up.
void calibrate() {
    if (g_calibrations >= 5) return;
    Pose p;
    double y0 = 0, p0 = 0;
    if (!foot_angles(y0, p0)) return;
    Sleep(60);
    const uintptr_t camera = g_game.camera();
    if (!camera || !mem::guarded_copy(p.camera, camera, sizeof p.camera) || !foot_angles(p.yaw, p.pitch)) return;
    if (std::abs(wrap(p.yaw - y0)) > 0.3 || std::abs(p.pitch - p0) > 0.3) return;
    for (const Pose& q : g_poses)
        if (std::abs(wrap(p.yaw - q.yaw)) < 8 && std::abs(p.pitch - q.pitch) < 8) return;
    g_poses.push_back(p);
    double lo = p.pitch, hi = p.pitch, turned = 0;
    for (const Pose& q : g_poses) {
        lo = std::min(lo, q.pitch);
        hi = std::max(hi, q.pitch);
        turned = std::max(turned, std::abs(wrap(q.yaw - p.yaw)));
    }
    if (g_poses.size() < 5 || hi - lo < 6 || turned < 15) {
        if (g_poses.size() > 40) g_poses.clear();
        return;
    }
    ++g_calibrations;
    if (find_direction()) {
        log("fc3diag: view direction found in the camera object %s: +0x%X stride %d, azimuth %.2f, z %+.0f (%zu poses)",
            mem::module_offset(camera).c_str(), g_direction.at * 4, g_direction.stride, g_direction.azimuth, g_direction.z,
            g_poses.size());
        Beep(900, 150);
        return;
    }
    log("fc3diag: view direction not found in the camera object %s (try %d)", mem::module_offset(camera).c_str(),
        g_calibrations);
    for (size_t i = g_poses.size() - 3; i < g_poses.size(); ++i) {
        std::string line;
        for (const float f : g_poses[i].camera) {
            char t[24];
            std::snprintf(t, sizeof t, " %.4g", f);
            line += t;
        }
        log("fc3diag:   yaw %.2f pitch %.2f:%s", g_poses[i].yaw, g_poses[i].pitch, line.c_str());
    }
    g_poses.clear();
}

// ---- 3. The search

// An object reached from a root (parent -1) or through the pointer at `offset` of its parent.
struct Node {
    uintptr_t at = 0;
    int parent = -1;
    uint32_t offset = 0, size = 0;
    const char* root = nullptr;
};

struct Block {  // a stretch of memory and its content when the search started
    uintptr_t at = 0;
    std::vector<uint32_t> base;
};

struct Candidate {
    uintptr_t at = 0;
    double base = 0;   // its value when the search started
    double scale = 1;  // its value per degree of the view
    size_t node = 0;   // the first object that holds it
    const char* verdict = "not tested";
    bool source = false;
};

// The heap: committed, private, writable regions, without the threads' stacks (a guard page in their allocation).
std::vector<mem::Range> heap_regions() {
    std::vector<std::pair<mem::Range, void*>> all;
    std::set<void*> stacks;
    MEMORY_BASIC_INFORMATION m{};
    for (uintptr_t p = 0x10000; p < mem::kUserEnd && VirtualQuery(reinterpret_cast<void*>(p), &m, sizeof m);) {
        const uintptr_t begin = reinterpret_cast<uintptr_t>(m.BaseAddress), end = begin + m.RegionSize;
        if (end <= p) break;
        if (m.State == MEM_COMMIT && m.Type == MEM_PRIVATE) {
            if (m.Protect & PAGE_GUARD) stacks.insert(m.AllocationBase);
            else if (m.Protect == PAGE_READWRITE) all.push_back({{begin, end}, m.AllocationBase});
        }
        p = end;
    }
    std::vector<mem::Range> out;
    for (const auto& [r, allocation] : all)
        if (!stacks.contains(allocation)) out.push_back(r);
    return out;  // in address order
}

const mem::Range* region_of(const std::vector<mem::Range>& regions, uintptr_t p) {
    auto it = std::upper_bound(regions.begin(), regions.end(), p,
                               [](uintptr_t v, const mem::Range& r) { return v < r.begin; });
    if (it == regions.begin()) return nullptr;
    --it;
    return p < it->end ? &*it : nullptr;
}

constexpr uint32_t kObject = 0x400;
constexpr size_t kMaxBytes = 6u << 20;

std::vector<Node> reach(Key key) {
    const auto regions = heap_regions();
    std::vector<Node> nodes;
    std::set<uintptr_t> seen;
    size_t bytes = 0;
    const auto add = [&](uintptr_t at, uint32_t size, int parent, uint32_t offset, const char* root) {
        const mem::Range* r = at && !(at & 3) ? region_of(regions, at) : nullptr;
        if (!r || bytes >= kMaxBytes || !seen.insert(at).second) return;
        size = uint32_t(std::min<uintptr_t>(size, r->end - at)) & ~3u;
        nodes.push_back({at, parent, offset, size, root});
        bytes += size;
    };
    const uintptr_t input = g_game.input();
    add(camera_c(), 0x1000, -1, 0, "C");
    add(input ? mem::rdp(input + kLink) : 0, kObject, -1, 0, "link");
    add(input, 0x200, -1, 0, "input");
    for (int i = 0; i < kListeners; ++i)
        if (const uintptr_t self = g_live[i].self.load(); self && (key & (1u << i))) {
            add(self, 0x100, -1, 0, kNames[i]);
            add(mem::rdp(self + 8), 0x800, -1, 0, "its owner");  // listener+8: the object it belongs to
        }
    // Breadth first: the nearest objects are in when the size limit ends it.
    size_t begin = 0;
    for (int depth = 0; depth < 3; ++depth) {
        const size_t end = nodes.size();
        for (size_t i = begin; i < end && bytes < kMaxBytes; ++i) {
            std::vector<uint32_t> words(nodes[i].size / 4);
            if (words.empty() || !mem::guarded_copy(words.data(), nodes[i].at, words.size() * 4)) continue;
            for (size_t w = 0; w < words.size(); ++w) add(words[w], kObject, int(i), uint32_t(w * 4), nullptr);
        }
        begin = end;
    }
    return nodes;
}

size_t node_of(const std::vector<Node>& nodes, uintptr_t at) {
    for (size_t i = 0; i < nodes.size(); ++i)
        if (at >= nodes[i].at && at < nodes[i].at + nodes[i].size) return i;
    return nodes.size();
}

// "[[C+0x24]+0x10]+0x8C", and the object's vtable.
std::string path(const std::vector<Node>& nodes, const Candidate& c) {
    if (c.node >= nodes.size()) return "?";
    char t[64];
    std::snprintf(t, sizeof t, "+0x%X", unsigned(c.at - nodes[c.node].at));
    std::string s = t, open;
    size_t n = c.node;
    while (nodes[n].parent >= 0) {
        std::snprintf(t, sizeof t, "+0x%X]", nodes[n].offset);
        s = t + s;
        open += '[';
        n = size_t(nodes[n].parent);
    }
    s = open + nodes[n].root + s;
    uintptr_t vtable = 0;
    if (mem::rd(nodes[c.node].at, vtable) && mem::in_module(vtable)) s += " (object " + mem::module_offset(vtable) + ")";
    return s;
}

// The objects' memory, each byte once.
std::vector<Block> blocks_of(const std::vector<Node>& nodes) {
    std::vector<mem::Range> r;
    for (const Node& n : nodes) r.push_back({n.at, n.at + n.size});
    std::sort(r.begin(), r.end(), [](const mem::Range& a, const mem::Range& b) { return a.begin < b.begin; });
    std::vector<mem::Range> joined;
    for (const mem::Range& x : r) {
        if (!joined.empty() && x.begin <= joined.back().end) joined.back().end = std::max(joined.back().end, x.end);
        else joined.push_back(x);
    }
    std::vector<Block> out;
    for (const mem::Range& x : joined) {
        Block b{x.begin, std::vector<uint32_t>((x.end - x.begin) / 4)};
        if (!b.base.empty() && mem::guarded_copy(b.base.data(), b.at, b.base.size() * 4)) out.push_back(std::move(b));
    }
    return out;
}

// A view that holds still for a moment: what the objects hold and what is drawn then agree.
bool steady(View& v) {
    View a;
    if (!view(a)) {
        Sleep(60);
        return false;
    }
    Sleep(60);
    return view(v) && std::abs(wrap(v.yaw - a.yaw)) < 0.4 && std::abs(v.pitch - a.pitch) < 0.4;
}

constexpr double kScales[] = {1 / kDeg, -1 / kDeg, 1, -1};  // radians or degrees per degree, either sign
constexpr double kTolerance = 1.2;                          // degrees

bool follows(double base, double value, double scale, double turned) {
    return std::abs(wrap((value - base) / scale - turned)) < kTolerance;
}

// 4. One write of a few degrees: the view follows a source, which keeps it. Moved back afterwards.
void write_test(Candidate& c, const View& base) {
    constexpr double kMove = 5;
    View before, after;
    float x = 0, now = 0;
    const ULONGLONG until = GetTickCount64() + 4000;
    while (!steady(before))
        if (GetTickCount64() > until) {
            c.verdict = "not tested (the view kept moving)";
            return;
        }
    if (!mem::rd(c.at, x) || !follows(c.base, x, c.scale, wrap(before.yaw - base.yaw))) {
        c.verdict = "not tested (no longer follows)";
        return;
    }
    const float moved = float(x + kMove * c.scale);
    if (!mem::guarded_store(c.at, &moved, 4)) return;
    Sleep(120);
    if (!mem::rd(c.at, now) || !view(after)) return;
    const bool kept = std::abs((now - moved) / c.scale) < 1.5;
    const bool turns = std::abs(wrap(after.yaw - before.yaw) - kMove) < 2;
    if (kept) {
        const float back = float(now - kMove * c.scale);
        mem::guarded_store(c.at, &back, 4);
        Sleep(120);
    }
    c.source = kept && turns;
    c.verdict = c.source ? "SOURCE (kept, the view turned)"
                : kept   ? "kept, the view didn't turn"
                : turns  ? "the view turned, the value didn't stay"
                         : "undone (a copy)";
}

std::map<Key, int> g_done;  // finished searches per state

void search(Key key) {
    View base;
    if (!steady(base)) return;
    const auto nodes = reach(key);
    const auto blocks = blocks_of(nodes);
    size_t bytes = 0;
    for (const Block& b : blocks) bytes += b.base.size() * 4;
    if (View still; !view(still) || std::abs(wrap(still.yaw - base.yaw)) > 0.5 || std::abs(still.pitch - base.pitch) > 0.5)
        return;  // the view moved while the objects were read: again
    log("fc3diag: search starts: %s; %zu objects, %zu KB, view yaw %.1f pitch %.1f", describe(key).c_str(), nodes.size(),
        bytes / 1024, base.yaw, base.pitch);
    std::vector<Candidate> found[2];  // yaw, pitch
    int checks[2] = {};
    double last[2] = {};  // the turn at the last check
    const ULONGLONG start = GetTickCount64();
    ULONGLONG yaw_done = 0;
    while (checks[0] < 4 || checks[1] < 4) {
        const ULONGLONG now = GetTickCount64();
        if (now - start > 90000 || (yaw_done && now - yaw_done > 12000)) break;
        if (state() != key) {
            log("fc3diag: search ends early: now %s", describe(state()).c_str());
            return;
        }
        View v;
        if (!steady(v)) continue;
        const double turned[2] = {wrap(v.yaw - base.yaw), v.pitch - base.pitch};
        for (int axis = 0; axis < 2; ++axis) {
            const double t = turned[axis], least = axis == 0 ? 8 : 5;
            if (checks[axis] >= 4 || std::abs(t) < least || std::abs(t - last[axis]) < least) continue;
            if (!checks[axis]) {
                std::vector<uint32_t> words;
                for (const Block& b : blocks) {
                    words.resize(b.base.size());
                    if (!mem::guarded_copy(words.data(), b.at, words.size() * 4)) continue;
                    for (size_t i = 0; i < words.size(); ++i) {
                        if (words[i] == b.base[i]) continue;
                        float x0 = 0, x1 = 0;
                        std::memcpy(&x0, &b.base[i], 4);
                        std::memcpy(&x1, &words[i], 4);
                        if (!(std::abs(x0) < 4000) || !(std::abs(x1) < 4000)) continue;
                        for (const double s : kScales)
                            if (follows(x0, x1, s, t)) found[axis].push_back({b.at + i * 4, x0, s});
                    }
                }
            } else {
                std::erase_if(found[axis], [&](const Candidate& c) {
                    float x = 0;
                    return !mem::rd(c.at, x) || !std::isfinite(x) || !follows(c.base, x, c.scale, t);
                });
            }
            last[axis] = t;
            if (++checks[axis] == 4 && axis == 0) yaw_done = now;
            log("fc3diag:   %s turned %.1f: %zu values follow", axis ? "pitch" : "yaw", t, found[axis].size());
        }
    }
    if (checks[0] < 4) {
        log("fc3diag: search ends: the view didn't turn enough (%d yaw, %d pitch checks)", checks[0], checks[1]);
        return;
    }
    ++g_done[search_key(key)];
    // The nearest to the player first.
    for (auto& list : found) {
        for (Candidate& c : list) c.node = node_of(nodes, c.at);
        std::stable_sort(list.begin(), list.end(), [](const Candidate& a, const Candidate& b) { return a.node < b.node; });
    }
    for (size_t i = 0; i < found[0].size() && i < 24 && state() == key; ++i) write_test(found[0][i], base);
    for (int axis = 0; axis < 2; ++axis)
        for (size_t i = 0; i < found[axis].size() && i < 40; ++i) {
            const Candidate& c = found[axis][i];
            log("fc3diag:   %s 0x%X, %+.4f per degree, %s%s%s", axis ? "pitch" : "yaw", unsigned(c.at), c.scale,
                path(nodes, c).c_str(), axis ? "" : ": ", axis ? "" : c.verdict);
        }
    // 5. Who writes it: the sources, else the first copies.
    std::vector<uintptr_t> watch;
    for (const bool sources : {true, false})
        for (const Candidate& c : found[0])
            if (c.source == sources && watch.size() < 2) watch.push_back(c.at);
    for (const uintptr_t at : watch) {
        char t[16];
        std::snprintf(t, sizeof t, "%X", unsigned(at));
        writewatch::request(t, 3, describe(key).c_str());
        Sleep(4500);
    }
    log("fc3diag: search done: %s", describe(key).c_str());
    Beep(1300, 150);
    Beep(1300, 150);
}

// ---- The thread

void log_state(Key key) {
    View v;
    const bool known = view(v);
    float a[3] = {}, b[3] = {};
    if (const uintptr_t c = camera_c()) {
        mem::guarded_copy(a, c + kAnglesA, sizeof a);
        mem::guarded_copy(b, c + kAnglesB, sizeof b);
    }
    log("fc3diag: state: %s | view%s yaw %.1f pitch %.1f | A yaw %.1f pitch %.1f, B yaw %.1f pitch %.1f",
        describe(key).c_str(), known ? "" : " (unknown)", v.yaw, v.pitch, a[2] * kDeg, a[0] * kDeg, b[2] * kDeg, b[0] * kDeg);
    float fa[3] = {}, fb[3] = {}, rates[2] = {};
    uint8_t flags = 0;
    if (const uintptr_t c = camera_c()) {
        mem::guarded_copy(fa, c + kFreeA, sizeof fa);
        mem::guarded_copy(fb, c + kFreeB, sizeof fb);
        mem::guarded_copy(&flags, c + kFreeLook, 1);
    }
    mem::guarded_copy(rates, g_game.input() + kRates, sizeof rates);
    log("fc3diag:   free look %s: A yaw %.1f pitch %.1f, B yaw %.1f pitch %.1f | stick rates yaw %.3f pitch %.3f | gyro "
        "goes to %s",
        flags & 1 ? "on" : "off", fa[2] * kDeg, fa[0] * kDeg, fb[2] * kDeg, fb[0] * kDeg, rates[1], rates[0], turning());
}

// The actions each listener got since the last call.
void log_events() {
    static uint32_t logged[kListeners][kActions] = {};
    for (int i = 0; i < kListeners; ++i) {
        std::string s;
        for (int k = 0; k < kActions; ++k) {
            Action& a = g_live[i].actions[k];
            const uint32_t count = a.count;
            if (count == logged[i][k]) continue;
            char t[128];
            std::snprintf(t, sizeof t, " %08X x%u (%u values, last %.3g %.3g, most %.3g %.3g)", a.hash, count - logged[i][k],
                          a.values, a.last[0], a.last[1], a.most[0], a.most[1]);
            s += t;
            logged[i][k] = count;
            a.most[0] = a.most[1] = 0;
        }
        if (!s.empty()) log("fc3diag:   events %s:%s", kNames[i], s.c_str());
    }
}

DWORD WINAPI run(void*) {
    Key shown = 0, last = 0;
    ULONGLONG shown_at = 0, since = 0;
    for (;;) {
        Sleep(50);
        const Key key = state();
        const ULONGLONG now = GetTickCount64();
        if (key != last) {
            last = key;
            since = now;
        }
        if (now - since < 700) continue;  // only a state that lasts
        if (key != shown || (key && search_key(key) != kOnFoot && now - shown_at > 5000)) {
            log_state(key);
            log_events();
            shown = key;
            shown_at = now;
        }
        if (g_direction.at < 0) {
            if (key & kOnFoot) calibrate();
        } else if (const Key as = search_key(key); searched(key) && g_done[as] < (as == kOnFoot ? 1 : 2)) {
            search(key);
        }
    }
}

}  // namespace

void start(uintptr_t module, const Game& game) {
    g_game = game;
    g_module = module;
    log("fc3diag: DIAGNOSTIC BUILD (Far Cry 3), not a release");
    find_seat();
    hook_listeners();
    if (settings::get_string(L"WriteWatch").empty()) writewatch::start(module);
    if (HANDLE t = CreateThread(nullptr, 0, &run, nullptr, 0, nullptr)) CloseHandle(t);
}

const char* turning() {
    const ULONGLONG now = GetTickCount64();
    if (g_game.on_foot && g_game.on_foot()) return "on-foot camera";
    if (now - g_mounted.load(std::memory_order_acquire) < 250) return "mounted weapon";
    if (now - g_free.load(std::memory_order_acquire) < 250) return "free look";
    return "nothing";
}

bool off_foot() {
    const ULONGLONG now = GetTickCount64();
    return now - g_mounted.load(std::memory_order_acquire) < 250 || now - g_free.load(std::memory_order_acquire) < 250;
}

}  // namespace gyro4all::dunia::diag
