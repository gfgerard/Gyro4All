// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

// The camera search. A Godot game has no common look state: its scripts turn a node (often the body for the yaw, a head or
// the camera for the pitch), sometimes rebuilt each frame from their own variables. All of them are readable through the
// engine's reflection, so nothing is guessed from names:
// 1. Every node rotation and script variable (numbers, Vector2, Vector3; also those of objects the scripts hold) is read
//    while the camera rests, and again when it rests after a turn (a smoothed camera has caught up by then). The turn may
//    come from the mouse, the stick, or the gyro as right-stick input. What changed by the same angle twice follows it.
// 2. The followers are tested live, one by one, with the gyro held: a 2 degree turn that must stay written and turn the
//    camera, then taken back. Script variables go first: a node rebuilt from a variable doesn't keep a write.
// 3. A node that passes, with a script variable that always holds the same angle: the script only copies it to the node when
//    look input arrives, and would undo the gyro's turn then. Both are turned.
#include "godot_search.hpp"

#include "log.hpp"

#include <cmath>
#include <map>
#include <unordered_set>

namespace gyro4all::godot {
namespace {

constexpr size_t kMaxNodes = 4000, kMaxSlots = 6000, kMaxTests = 12;
constexpr int kMaxRounds = 6, kMaxRetries = 3;
constexpr int kMaxHolds = 30, kMaxScans = 12;  // then the search doesn't stop the gyro any more, or ends
constexpr int64_t kScriptVariable = 4096;  // PROPERTY_USAGE_SCRIPT_VARIABLE
constexpr double kTestTurn = 2, kRest = 0.3;
constexpr ULONGLONG kRestMs = 150, kHoldMs = 600, kTestMs = 700, kKeptMs = 120, kRecollectMs = 15000;

struct Property {
    std::string name;
    Variant key;
};

// A script's variables that can hold an angle or an object, from any instance of it.
const std::vector<Property>& script_properties(Object* object) {
    static const std::vector<Property> none;
    // Never destroyed: Godot is gone when this DLL's statics would be.
    static auto& known = *new std::map<ObjectId, std::vector<Property>>;
    Variant script;
    if (!call(object, "get_script", script) || script.type() != ObjectType) return none;
    const ObjectId id = id_of(script.object());
    if (!id) return none;
    const auto [it, added] = known.try_emplace(id);
    if (!added) return it->second;
    Variant list;
    if (!call(object, "get_property_list", list)) return it->second;
    const Variant kName = Variant::name("name"), kType = Variant::name("type"), kUsage = Variant::name("usage");
    for (Variant& entry : items(list)) {
        Variant name, type, usage;
        if (!call(entry, "get", usage, {&kUsage}) ||
            !(usage.integer() & kScriptVariable) || !call(entry, "get", type, {&kType}) || !call(entry, "get", name, {&kName}))
            continue;
        const int64_t k = type.integer();
        // Nil: a variable without a declared type.
        if (k != Nil && k != Float && k != Vector2 && k != Vector3 && k != ObjectType) continue;
        std::string text = name.text();
        Variant key = Variant::name(text);
        it->second.push_back({std::move(text), std::move(key)});
    }
    return it->second;
}

double angle_difference(int axis, double change, double scale) {
    const double degrees = change / scale;
    return axis == Yaw ? std::remainder(degrees, 360.0) : degrees;
}

// The path bind() finds a node by: from the camera, or absolute for one outside its part of the scene (an autoload), whose
// distance from the camera changes between levels.
std::string node_path(Object* camera, Object* node) {
    const std::string from = call_text(camera, "get_path"), to = call_text(node, "get_path");
    const std::vector<std::string> a = split(from, '/'), b = split(to, '/');
    if (a.size() < 2 || b.size() < 2 || a[1] != b[1]) return to;
    Variant argument = Variant::object(node), path;
    return call(camera, "get_path_to", path, {&argument}) ? path.text() : to;
}

}  // namespace

bool Value::read(double& out) const {
    const Variant v = get(from_id(object), property);
    Vec3 vector;
    const bool ok = component < 0 ? v.number(out) : v.vector(vector) && ((out = component == 0 ? vector.x : vector.y), true);
    return ok && std::isfinite(out);
}

bool Value::add(double change) const {
    Object* holder = from_id(object);
    const Variant v = get(holder, property);
    if (component < 0) {
        double number = 0;
        if (!v.number(number)) return false;
        set(holder, property, Variant::of(number + change));
        return true;
    }
    Vec3 vector;
    if (!v.vector(vector)) return false;
    (component == 0 ? vector.x : vector.y) += change;
    set(holder, property, v.type() == Vector2 ? Variant::vector2(vector.x, vector.y) : Variant::of(vector));
    return true;
}

bool View::turn(int which, double degrees) const {
    bool first = !axis[which].empty();
    for (size_t i = 0; i < axis[which].size(); ++i) {
        const bool ok = axis[which][i].value.add(degrees * axis[which][i].target.scale);
        if (i == 0) first = ok;
    }
    return first;
}

bool bind(Object* camera, const Target& target, BoundTarget& out) {
    const Variant path = Variant::path(target.path);
    Variant node;
    if (!call(camera, "get_node_or_null", node, {&path})) return false;
    Object* object = node.object();
    const std::vector<std::string> members = split(target.member, ':');
    if (!object || members.empty()) return false;
    out.node = id_of(object);
    for (size_t i = 0; i + 1 < members.size() && object; ++i) object = get(object, Variant::name(members[i])).object();
    if (!object) return false;
    out.target = target;
    out.value.object = id_of(object);
    out.value.property = Variant::name(members.back());
    out.value.component = target.component;
    double now = 0;
    return out.value.read(now);
}

void Search::start(Object* camera, const View& known) {
    *this = {};
    view_ = known;
    phase_ = Phase::Watch;
    log("godot: looking for what turns the camera %s: turn it with the stick or mouse, and let it rest now and then",
        call_text(camera, "get_path").c_str());
}

void Search::add_script_values(Object* holder, ObjectId node, const std::string& prefix, const std::string& label, int chain) {
    for (const Property& p : script_properties(holder)) {
        if (slots_.size() >= kMaxSlots) return;
        const Variant v = get(holder, p.key);
        const int type = v.type();
        if (type == ObjectType) {
            // One level into the plain objects a script keeps its state in; nodes are visited on their own.
            Object* inner = prefix.empty() ? v.object() : nullptr;
            if (inner && !is_class(inner, "Node")) add_script_values(inner, node, p.name + ":", label, chain);
            continue;
        }
        if (type != Float && type != Vector2 && type != Vector3) continue;
        Slot s;
        s.object = id_of(holder);
        s.property = p.key;
        s.member = prefix + p.name;
        s.label = label + "." + s.member;
        s.node = node;
        s.script = true;
        s.chain = chain;
        s.vector = type != Float;
        slots_.push_back(std::move(s));
    }
}

void Search::add_node(Object* node, int chain) {
    const std::string label = call_text(node, "get_name");
    add_script_values(node, id_of(node), "", label, chain);
    if (slots_.size() >= kMaxSlots || !is_class(node, "Node3D")) return;
    Slot s;
    s.object = s.node = id_of(node);
    s.property = Variant::name("rotation");
    s.member = "rotation";
    s.label = label + ".rotation";
    s.chain = chain;
    s.vector = true;
    slots_.push_back(std::move(s));
}

void Search::collect(Object* camera) {
    LARGE_INTEGER frequency, begin, end;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&begin);
    slots_.clear();
    std::unordered_set<ObjectId> seen;
    std::vector<ObjectId> queue;
    int level = 0;
    for (Object* node = camera; node; node = call_object(node, "get_parent"), ++level) {
        seen.insert(id_of(node));
        add_node(node, level);
        queue.push_back(id_of(node));
    }
    // Then everything, nearest to the camera first: each parent's other descendants, up to the root (autoloads).
    const size_t chain = queue.size();
    size_t nodes = chain;
    for (size_t top = 0; top < chain && nodes < kMaxNodes; ++top) {
        std::vector<ObjectId> open{queue[top]};
        for (size_t i = 0; i < open.size() && nodes < kMaxNodes; ++i) {
            Object* parent = from_id(open[i]);
            const int64_t children = call_int(parent, "get_child_count");
            for (int64_t c = 0; c < children && nodes < kMaxNodes; ++c) {
                const Variant index = Variant::of(c);
                Variant child;
                if (!call(parent, "get_child", child, {&index})) continue;
                Object* node = child.object();
                if (!node || !seen.insert(id_of(node)).second) continue;
                ++nodes;
                add_node(node, -1);
                open.push_back(id_of(node));
            }
        }
    }
    QueryPerformanceCounter(&end);
    collected_at_ = GetTickCount64();
    log("godot: search: %zu nodes, %zu values in %.1f ms", nodes, slots_.size(),
        double(end.QuadPart - begin.QuadPart) * 1000 / double(frequency.QuadPart));
}

void Search::snapshot(const Angles& angles, bool compare) {
    const double turned[2] = {angles.yaw - snapshot_.yaw, angles.pitch - snapshot_.pitch};
    for (Slot& s : slots_) {
        const Variant v = get(from_id(s.object), s.property);
        double now[2]{};
        Vec3 vector;
        bool ok = s.vector ? v.vector(vector) : v.number(now[0]);
        if (s.vector) now[0] = vector.x, now[1] = vector.y;
        ok = ok && std::isfinite(now[0]) && std::isfinite(now[1]);
        for (int c = 0; c < (s.vector ? 2 : 1); ++c)
            for (int a = 0; a < 2; ++a) {
                if (!ok || !s.valid) s.follower[c][a] = {};
                else if (compare) s.follower[c][a].add(a, turned[a], now[c] - s.last[c]);
            }
        s.last[0] = now[0], s.last[1] = now[1];
        s.valid = ok;
    }
    snapshot_ = angles;
    have_snapshot_ = true;
}

bool Search::any_follower() const {
    for (const Slot& s : slots_)
        for (int c = 0; c < 2; ++c)
            for (int a = 0; a < 2; ++a)
                if (view_.axis[a].empty() && s.follower[c][a].hits > 0 && !s.failed[c][a]) return true;
    return false;
}

Value Search::value(const Pick& pick) const {
    const Slot& s = slots_[pick.slot];
    return {s.object, s.property, s.vector ? pick.component : -1};
}

BoundTarget Search::bound(Object* camera, const Pick& pick, int axis) const {
    const Slot& s = slots_[pick.slot];
    BoundTarget b;
    b.value = value(pick);
    b.node = s.node;
    b.target = {node_path(camera, from_id(s.node)), s.member, b.value.component, s.follower[pick.component][axis].scale};
    return b;
}

bool Search::begin_tests() {
    for (int axis = 0; axis < 2; ++axis) {
        if (!view_.axis[axis].empty() || rounds_[axis] >= kMaxRounds) continue;
        picks_.clear();
        // Scripts on the camera's parents, other scripts, the parents themselves, other nodes.
        for (int rank = 0; rank < 4; ++rank)
            for (size_t i = 0; i < slots_.size(); ++i) {
                const Slot& s = slots_[i];
                if ((s.script ? 0 : 2) + (s.chain >= 0 ? 0 : 1) != rank) continue;
                for (int c = 0; c < (s.vector ? 2 : 1); ++c)
                    if (s.follower[c][axis].follows() && !s.failed[c][axis] && picks_.size() < kMaxTests) picks_.push_back({i, c});
            }
        if (picks_.empty()) continue;
        std::string names;
        for (const Pick& p : picks_)
            names += (names.empty() ? "" : ", ") + slots_[p.slot].label + (slots_[p.slot].vector ? p.component ? ".y" : ".x" : "");
        log("godot: search: %s followed by %s", axis == Yaw ? "yaw" : "pitch", names.c_str());
        axis_ = axis;
        pick_ = 0;
        writing_ = false;
        ++rounds_[axis];
        holds_ = 0;
        phase_ = Phase::Test;
        return true;
    }
    return false;
}

void Search::begin_test() {
    const Value v = value(picks_[pick_]);
    const double scale = slots_[picks_[pick_].slot].follower[picks_[pick_].component][axis_].scale;
    double now = 0;
    // The pitch goes towards level, away from the game's limits.
    turn_ = axis_ == Pitch && still_at_.pitch > 0 ? -kTestTurn : kTestTurn;
    change_ = turn_ * scale;
    test_from_ = still_at_;
    reverted_ = 0;
    good_since_ = 0;
    test_start_ = GetTickCount64();
    writing_ = v.read(now) && v.add(change_);
    written_ = now + change_;
}

void Search::end_test(bool undo) {
    if (undo && writing_) value(picks_[pick_]).add(-change_);
    writing_ = false;
    still_since_ = 0;  // the next one waits for the camera to rest again
}

bool Search::test_frame(Object* camera, const Angles& angles, bool look) {
    const ULONGLONG now = GetTickCount64();
    if (!writing_) {
        if (look || !still_since_ || now - still_since_ < kRestMs) return false;
        begin_test();
        if (writing_) return false;
    }
    Slot& slot = slots_[picks_[pick_].slot];
    const int component = picks_[pick_].component;
    const double scale = slot.follower[component][axis_].scale;
    double held = 0;
    const bool readable = writing_ && value(picks_[pick_]).read(held);
    const bool kept = readable && std::abs(angle_difference(axis_, held - written_, scale)) < 0.25;
    if (look) return end_test(readable), false;  // the player turns: no verdict, tested again at the next rest
    const double moved = (angles.of(axis_) - test_from_.of(axis_)) / turn_;
    const bool back = readable && std::abs(angle_difference(axis_, held - (written_ - change_), scale)) < 0.25;
    reverted_ = back ? reverted_ + 1 : 0;
    good_since_ = kept && moved > 0.7 && moved < 1.4 ? (good_since_ ? good_since_ : now) : 0;
    const bool passed = good_since_ && now - good_since_ >= kKeptMs;
    if (!passed && readable && reverted_ < 4 && now - test_start_ < kTestMs) return false;
    // Neither kept nor taken back: something else changed the value meanwhile (input not seen here). Again, a few times.
    if (!passed && readable && !kept && !back && ++retries_ <= kMaxRetries) return end_test(true), false;
    retries_ = 0;

    log("godot: search: test %s%s: %s (the camera turned %.0f%% of it)", slot.label.c_str(),
        slot.vector ? component ? ".y" : ".x" : "", passed ? "turns the camera" : kept ? "kept, but the camera doesn't follow" : "undone by the game",
        moved * 100);
    end_test(kept);
    if (!passed) {
        slot.failed[component][axis_] = true;
        if (++pick_ >= picks_.size() && !begin_tests()) phase_ = Phase::Watch, have_snapshot_ = false;
        return false;
    }
    view_.axis[axis_] = {bound(camera, picks_[pick_], axis_)};
    if (!slot.script) {
        double own = 0;
        value(picks_[pick_]).read(own);
        for (size_t i = 0; i < pick_; ++i) {
            const Slot& other = slots_[picks_[i].slot];
            const double other_scale = other.follower[picks_[i].component][axis_].scale;
            double copy = 0;
            if (!other.script || !value(picks_[i]).read(copy) ||
                std::abs(std::remainder(own / scale - copy / other_scale, 360.0)) > 0.3)
                continue;
            view_.axis[axis_].push_back(bound(camera, picks_[i], axis_));
        }
    }
    // The same turns may have shown the other axis already.
    if (begin_tests()) return true;
    phase_ = view_.axis[Yaw].empty() || view_.axis[Pitch].empty() ? Phase::Watch : Phase::Off;
    have_snapshot_ = false;
    hold_ = false;
    return true;
}

// The gyro (as the game's right stick meanwhile) stops for a moment now and then, so the camera can rest: a pad in the hands
// never lets it. Not for ever: a camera that finds no rest, or a search that finds nothing, would keep cutting the gyro.
void Search::hold_for_rest(ULONGLONG now) {
    hold_ = false;
    if (!hold_until_) {
        if (holds_ >= kMaxHolds) return;
        ++holds_;
        hold_until_ = now + kHoldMs;
    }
    hold_ = now < hold_until_;
    if (now > hold_until_ + 3 * kHoldMs) hold_until_ = 0;
}

void Search::give_up(const char* why) {
    log("godot: search: %s: given up for this camera, the gyro goes on as the right stick where it isn't known", why);
    phase_ = Phase::Off;
    hold_ = false;
}

bool Search::frame(Object* camera, const Angles& angles, bool gameplay, bool look) {
    if (phase_ == Phase::Off) return false;
    const ULONGLONG now = GetTickCount64();
    if (!gameplay) {
        if (writing_) end_test(true);
        hold_ = false;
        have_snapshot_ = false;
        still_since_ = 0;
        return false;
    }
    if (!writing_ && (!still_since_ || std::abs(angles.yaw - still_at_.yaw) > kRest || std::abs(angles.pitch - still_at_.pitch) > kRest)) {
        still_at_ = angles;
        still_since_ = now;
    }
    if (phase_ == Phase::Test) {
        const bool found = test_frame(camera, angles, look);
        if (phase_ != Phase::Test) hold_ = false, hold_until_ = 0;
        else if (writing_) hold_ = true, hold_until_ = 0;
        else hold_for_rest(now);
        return found;
    }
    const bool rests = now - still_since_ >= kRestMs;
    // The pitch alone turns nothing: the yaw's rounds decide while it is missing.
    if (rounds_[view_.axis[Yaw].empty() ? Yaw : Pitch] >= kMaxRounds) return give_up("no value passed the tests"), false;
    if (!have_snapshot_) {
        hold_for_rest(now);
        if (!rests) return false;
        hold_ = false;
        hold_until_ = 0;
        // A new scan of the scene forgets what followed the camera so far: only when nothing did.
        if (slots_.empty() || (now - collected_at_ > kRecollectMs && !any_follower())) {
            if (++scans_ > kMaxScans) return give_up("no value follows the camera"), false;
            collect(camera);
        }
        snapshot(angles, false);
        return false;
    }
    const bool turned = std::abs(angles.yaw - snapshot_.yaw) >= 1.5 * kMinTurn || std::abs(angles.pitch - snapshot_.pitch) >= 1.5 * kMinTurn;
    if (!turned) {
        hold_ = false;
        hold_until_ = 0;
        return false;
    }
    hold_for_rest(now);
    if (!rests) return false;
    hold_until_ = 0;
    hold_ = false;
    snapshot(angles, true);
    if (!begin_tests() && now - collected_at_ > kRecollectMs && !any_follower()) have_snapshot_ = false;
    return false;
}

}  // namespace gyro4all::godot
