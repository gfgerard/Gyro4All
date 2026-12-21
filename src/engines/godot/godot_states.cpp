// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#include "godot_states.hpp"

#include "log.hpp"
#include "notify.hpp"
#include "settings.hpp"
#include "util.hpp"

#include <windows.h>

#include <fstream>

namespace gyro4all::godot {
namespace {

constexpr size_t kMaxNodes = 30000;

// An object prints with its instance id, which changes between runs: only whether there is one matters.
std::string plain(const Variant& v) {
    if (v.type() == ObjectType) return v.object() ? "<object>" : "<null>";
    return v.type() == Nil ? "<null>" : v.text();
}

void write_script(std::ofstream& out, Object* holder, const std::string& where, bool nested) {
    Variant list;
    if (!call_object(holder, "get_script") || !call(holder, "get_property_list", list)) return;
    const Variant kName = Variant::name("name"), kUsage = Variant::name("usage");
    for (Variant& entry : items(list)) {
        Variant name, usage;
        if (!call(entry, "get", usage, {&kUsage}) || !(usage.integer() & 4096) || !call(entry, "get", name, {&kName})) continue;
        const std::string text = name.text();
        const Variant value = get(holder, Variant::name(text));
        const int type = value.type();
        if (type != Nil && type != Bool && type != Int && type != Float && type != String && type != StringName && type != ObjectType) continue;
        std::string shown = plain(value);
        if (shown.size() > 80 || shown.find('\n') != std::string::npos) continue;
        out << where << (nested ? ":" : "|") << text << "|" << shown << "\n";
        Object* inner = nested ? nullptr : value.object();
        if (inner && !is_class(inner, "Node")) write_script(out, inner, where + "|" + text, true);
    }
}

void dump(Object* camera, Object* root, bool play) {
    static int count = 0;
    const std::wstring path = settings::mod_dir() + L"\\godot-states-" + std::to_wstring(++count) + (play ? L"-play.txt" : L"-state.txt");
    std::ofstream out(path.c_str(), std::ios::binary);
    out << "camera " << call_text(camera, "get_path") << "\n";
    std::vector<ObjectId> open{id_of(root)};
    for (size_t i = 0; i < open.size() && i < kMaxNodes; ++i) {
        Object* node = from_id(open[i]);
        if (!node) continue;
        if (call_object(node, "get_script")) {
            const std::string where = call_text(node, "get_path");
            for (const char* flag : {"is_processing", "is_physics_processing", "is_processing_input", "is_processing_unhandled_input", "can_process", "is_visible_in_tree"}) {
                Variant value;
                if (call(node, flag, value)) out << where << "|" << flag << "()|" << value.text() << "\n";
            }
            write_script(out, node, where, false);
        }
        const int64_t children = call_int(node, "get_child_count");
        for (int64_t c = 0; c < children; ++c) {
            const Variant index = Variant::of(c);
            Variant child;
            if (call(node, "get_child", child, {&index})) open.push_back(id_of(child.object()));
        }
    }
    log("godot: states %d (%s): %zu nodes", count, play ? "play" : "no look", open.size());
    notify::show(std::to_wstring(count) + (play ? L": F8" : L": F6"), 2);
}

}  // namespace

std::vector<Condition> parse_conditions(const std::string& text) {
    std::vector<Condition> out;
    for (const std::string& part : split(text, ';')) {
        const std::vector<std::string> fields = split(part, '|');
        if (fields.size() != 3) {
            log("godot: profile: Look=: '%s' isn't node|member|value", part.c_str());
            continue;
        }
        Condition c{fields[0][0] == '!', fields[0], fields[1], fields[2]};
        if (c.negated) c.path.erase(0, 1);
        out.push_back(std::move(c));
    }
    return out;
}

std::string failed_condition(Object* camera, const std::vector<Condition>& conditions) {
    for (const Condition& c : conditions) {
        const Variant path = Variant::path(c.path);
        Variant node, value;
        if (!call(camera, "get_node_or_null", node, {&path})) continue;
        Object* object = node.object();
        const std::vector<std::string> members = split(c.member, ':');
        for (size_t i = 0; i + 1 < members.size() && object; ++i) object = get(object, Variant::name(members[i])).object();
        if (!object || members.empty()) continue;
        const std::string& last = members.back();
        if (last.ends_with("()")) {
            if (!call(object, last.substr(0, last.size() - 2).c_str(), value)) continue;
        } else {
            value = get(object, Variant::name(last));
        }
        if ((plain(value) == c.value) == c.negated) return c.member + "=" + plain(value);
    }
    return {};
}

void states_frame(Object* camera, Object* root) {
    static bool down[2]{};
    for (int i = 0; i < 2; ++i) {
        const bool now = (GetAsyncKeyState(i ? VK_F8 : VK_F6) & 0x8000) != 0;
        if (now && !down[i]) dump(camera, root, i == 1);
        down[i] = now;
    }
}

}  // namespace gyro4all::godot
