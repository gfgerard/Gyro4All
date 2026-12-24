// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#include "godot_api.hpp"

#include "log.hpp"
#include "mem.hpp"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <string_view>

namespace gyro4all::godot {
namespace {

struct CallError {
    int32_t error = 0, argument = 0, expected = 0;
};
struct Version {
    uint32_t major = 0, minor = 0, patch = 0;
    const char* text = nullptr;
};

using FromType = void (*)(void* variant, void* value);
using ToType = void (*)(void* value, void* variant);
using PtrConstructor = void (*)(void* base, const void* const* args);
using PtrDestructor = void (*)(void* base);

// GDExtensionInterface* function types of the ones used (unchanged since 4.1).
struct Interface {
    void (*get_godot_version)(Version*);
    void (*variant_new_nil)(void*);
    void (*variant_new_copy)(void*, const void*);
    void (*variant_destroy)(void*);
    void (*variant_call)(void* self, const void* method, const void* const* args, int64_t count, void* result, CallError*);
    int32_t (*variant_get_type)(const void*);
    void (*variant_get_indexed)(const void* self, int64_t index, void* result, uint8_t* valid, uint8_t* out_of_bounds);
    void (*variant_stringify)(const void*, void* string);
    FromType (*get_variant_from_type_constructor)(int32_t);
    ToType (*get_variant_to_type_constructor)(int32_t);
    PtrConstructor (*variant_get_ptr_constructor)(int32_t type, int32_t index);
    PtrDestructor (*variant_get_ptr_destructor)(int32_t);
    void (*string_new_with_utf8_chars)(void* string, const char*);
    int64_t (*string_to_utf8_chars)(const void* string, char*, int64_t);
    void* (*global_get_singleton)(const void* name);
    void* (*object_get_instance_from_id)(uint64_t);
    uint64_t (*object_get_instance_id)(const void*);
} g;

struct Entry {
    const char* name;
    void** slot;
};
#define ENTRY(function) {#function, reinterpret_cast<void**>(&g.function)}
const Entry kEntries[] = {
    ENTRY(get_godot_version), ENTRY(variant_new_nil), ENTRY(variant_new_copy), ENTRY(variant_destroy), ENTRY(variant_call),
    ENTRY(variant_get_type), ENTRY(variant_get_indexed), ENTRY(variant_stringify), ENTRY(get_variant_from_type_constructor),
    ENTRY(get_variant_to_type_constructor), ENTRY(variant_get_ptr_constructor), ENTRY(variant_get_ptr_destructor),
    ENTRY(string_new_with_utf8_chars), ENTRY(string_to_utf8_chars), ENTRY(global_get_singleton),
    ENTRY(object_get_instance_from_id), ENTRY(object_get_instance_id)};
#undef ENTRY

uint64_t (*g_variant_object_id)(const void*) = nullptr;  // variant_get_object_instance_id, 4.4 and later

struct Types {
    FromType from_int, from_float, from_vector2, from_vector3, from_string_name, from_node_path, from_object;
    ToType to_bool, to_int, to_float, to_vector2, to_vector3, to_transform, to_object;
    PtrConstructor name_from_string, path_from_string;
    PtrDestructor destroy_string, destroy_path;
} t;

bool g_double = false;  // real_t is a double (a precision=double build)
ApiState g_state = ApiState::Waiting;

bool inside(const std::vector<mem::Range>& ranges, uintptr_t address) {
    return std::any_of(ranges.begin(), ranges.end(), [&](const mem::Range& r) { return address >= r.begin && address < r.end; });
}

// The target of `lea r64, [rip+disp32]` at p (7 bytes), 0 if it isn't one.
uintptr_t lea_target(const uint8_t* p) {
    if ((p[0] != 0x48 && p[0] != 0x4C) || p[1] != 0x8D || (p[2] & 0xC7) != 0x05) return 0;
    int32_t disp;
    std::memcpy(&disp, p + 3, 4);
    return reinterpret_cast<uintptr_t>(p) + 7 + disp;
}

// gdextension_setup_interface(): a lea of each name, followed by the lea of its function. Fills g; false if this isn't it.
bool read_registrations(uintptr_t begin, uintptr_t end, const std::vector<mem::Range>& code, const std::vector<mem::Range>& data) {
    std::map<std::string_view, uintptr_t> found;
    const char* name = nullptr;
    for (uintptr_t p = begin; p + 7 <= end; ++p) {
        const uintptr_t target = lea_target(reinterpret_cast<const uint8_t*>(p));
        if (!target) continue;
        if (inside(code, target)) {
            if (name) found.try_emplace(name, target);
            name = nullptr;
        } else {
            name = inside(data, target) ? reinterpret_cast<const char*>(target) : nullptr;
        }
        p += 6;
    }
    for (const Entry& e : kEntries) {
        const auto it = found.find(e.name);
        if (it == found.end()) {
            log("godot: the interface function %s isn't registered where the others are", e.name);
            return false;
        }
        *e.slot = reinterpret_cast<void*>(it->second);
    }
    if (const auto it = found.find("variant_get_object_instance_id"); it != found.end())
        g_variant_object_id = reinterpret_cast<uint64_t (*)(const void*)>(it->second);
    return true;
}

bool find_interface() {
#if defined(_M_X64)
    const uintptr_t exe = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    const std::vector<mem::Range> code = mem::code_sections(exe), data = mem::readonly_sections(exe);
    static constexpr char kText[] = "\0get_godot_version";  // both terminators: 19 bytes
    std::vector<uint8_t> bytes(kText, kText + sizeof(kText)), mask(sizeof(kText), 0xFF);
    // find_pattern looks for the first byte with memchr: the terminator before the name is checked here instead.
    for (const uintptr_t name : mem::find_pattern(data, bytes.data() + 1, mask.data() + 1, bytes.size() - 1)) {
        char before = 1;
        if (!mem::rd(name - 1, before) || before != 0) continue;
        for (const mem::Range& r : code) {
            const uint8_t* p = reinterpret_cast<const uint8_t*>(r.begin);
            const uint8_t* const end = reinterpret_cast<const uint8_t*>(r.end) - 7;
            while (p < end && (p = static_cast<const uint8_t*>(std::memchr(p + 1, 0x8D, size_t(end - p)))) != nullptr) {
                if (lea_target(p - 1) != name) continue;
                DWORD64 base = 0;
                const RUNTIME_FUNCTION* f = RtlLookupFunctionEntry(reinterpret_cast<DWORD64>(p), &base, nullptr);
                if (f && read_registrations(base + f->BeginAddress, base + f->EndAddress, code, data)) return true;
            }
        }
    }
#endif
    return false;
}

struct GodotString {
    alignas(8) uint8_t bytes[16]{};
    explicit GodotString(const std::string& text) { g.string_new_with_utf8_chars(bytes, text.c_str()); }
    explicit GodotString(const Variant& value) { g.variant_stringify(value.raw(), bytes); }
    ~GodotString() { t.destroy_string(bytes); }
    GodotString(const GodotString&) = delete;
    GodotString& operator=(const GodotString&) = delete;
    std::string text() const {
        const int64_t n = g.string_to_utf8_chars(bytes, nullptr, 0);
        std::string out(size_t(std::max<int64_t>(n, 0)), '\0');
        if (n > 0) g.string_to_utf8_chars(bytes, out.data(), n);
        return out;
    }
};

// StringNames, kept for the whole session (Godot interns them anyway).
const void* interned(const std::string& text) {
    struct Name {
        alignas(8) uint8_t bytes[16]{};
    };
    static std::map<std::string, Name> names;
    const auto [it, added] = names.try_emplace(text);
    if (added) {
        GodotString string(text);
        const void* args[] = {string.bytes};
        t.name_from_string(it->second.bytes, args);
    }
    return it->second.bytes;
}

bool call_raw(void* self, const char* method, Variant& result, std::initializer_list<const Variant*> args) {
    const void* raw[8]{};
    size_t n = 0;
    for (const Variant* a : args) raw[n++] = a->raw();
    CallError error;
    result.clear();
    g.variant_call(self, interned(method), raw, int64_t(n), result.raw(), &error);
    return error.error == 0;
}

void resolve_types() {
    auto from = g.get_variant_from_type_constructor;
    auto to = g.get_variant_to_type_constructor;
    t.from_int = from(Int), t.from_float = from(Float), t.from_vector2 = from(Vector2), t.from_vector3 = from(Vector3);
    t.from_string_name = from(StringName), t.from_node_path = from(NodePath), t.from_object = from(ObjectType);
    t.to_bool = to(Bool), t.to_int = to(Int), t.to_float = to(Float), t.to_vector2 = to(Vector2), t.to_vector3 = to(Vector3);
    t.to_transform = to(Transform3D), t.to_object = to(ObjectType);
    // Constructors: 0 default, 1 copy, 2 from a String (both types).
    t.name_from_string = g.variant_get_ptr_constructor(StringName, 2);
    t.path_from_string = g.variant_get_ptr_constructor(NodePath, 2);
    t.destroy_string = g.variant_get_ptr_destructor(String);
    t.destroy_path = g.variant_get_ptr_destructor(NodePath);
}

}  // namespace

Variant::Variant() { g.variant_new_nil(bytes_); }
Variant::~Variant() { g.variant_destroy(bytes_); }
Variant::Variant(const Variant& other) { g.variant_new_copy(bytes_, other.bytes_); }
Variant& Variant::operator=(const Variant& other) {
    if (this != &other) {
        g.variant_destroy(bytes_);
        g.variant_new_copy(bytes_, other.bytes_);
    }
    return *this;
}
void Variant::clear() {
    g.variant_destroy(bytes_);
    g.variant_new_nil(bytes_);
}

Variant Variant::of(int64_t value) {
    Variant v;
    t.from_int(v.bytes_, &value);
    return v;
}
Variant Variant::of(double value) {
    Variant v;
    t.from_float(v.bytes_, &value);
    return v;
}
Variant Variant::of(const Vec3& value) {
    Variant v;
    double d[3] = {value.x, value.y, value.z};
    float f[3] = {float(value.x), float(value.y), float(value.z)};
    t.from_vector3(v.bytes_, g_double ? static_cast<void*>(d) : f);
    return v;
}
Variant Variant::vector2(double x, double y) {
    Variant v;
    double d[2] = {x, y};
    float f[2] = {float(x), float(y)};
    t.from_vector2(v.bytes_, g_double ? static_cast<void*>(d) : f);
    return v;
}
Variant Variant::object(Object* value) {
    Variant v;
    if (value) t.from_object(v.bytes_, &value);
    return v;
}
Variant Variant::name(const std::string& text) {
    Variant v;
    t.from_string_name(v.bytes_, const_cast<void*>(interned(text)));
    return v;
}
Variant Variant::path(const std::string& text) {
    Variant v;
    GodotString string(text);
    alignas(8) uint8_t path[16]{};
    const void* args[] = {string.bytes};
    t.path_from_string(path, args);
    t.from_node_path(v.bytes_, path);
    t.destroy_path(path);
    return v;
}

int Variant::type() const { return g.variant_get_type(bytes_); }
bool Variant::boolean() const { return integer() != 0; }
int64_t Variant::integer() const {
    void* self = const_cast<uint8_t*>(bytes_);
    if (type() == Bool) {
        uint8_t b = 0;
        t.to_bool(&b, self);
        return b != 0;
    }
    int64_t value = 0;
    if (type() == Int) t.to_int(&value, self);
    return value;
}
bool Variant::number(double& value) const {
    if (type() == Int) {
        value = double(integer());
        return true;
    }
    if (type() != Float) return false;
    t.to_float(&value, const_cast<uint8_t*>(bytes_));
    return true;
}
bool Variant::vector(Vec3& value) const {
    const int kind = type();
    if (kind != Vector2 && kind != Vector3) return false;
    double d[3]{};
    float f[3]{};
    (kind == Vector2 ? t.to_vector2 : t.to_vector3)(g_double ? static_cast<void*>(d) : f, const_cast<uint8_t*>(bytes_));
    value = g_double ? Vec3{d[0], d[1], d[2]} : Vec3{f[0], f[1], f[2]};
    return true;
}
bool Variant::basis(Vec3 (&rows)[3]) const {
    if (type() != Transform3D) return false;
    double d[12]{};
    float f[12]{};
    t.to_transform(g_double ? static_cast<void*>(d) : f, const_cast<uint8_t*>(bytes_));
    for (int i = 0; i < 3; ++i)
        rows[i] = g_double ? Vec3{d[i * 3], d[i * 3 + 1], d[i * 3 + 2]} : Vec3{f[i * 3], f[i * 3 + 1], f[i * 3 + 2]};
    return true;
}
Object* Variant::object() const {
    if (type() != ObjectType) return nullptr;
    // A freed object's Variant still holds its pointer, and calling anything on it (even get_instance_id) crashes a release
    // build. Its instance id is read from the Variant itself, and says whether the object lives.
    ObjectId id = 0;
    if (g_variant_object_id) id = g_variant_object_id(bytes_);
    else std::memcpy(&id, bytes_ + 8, sizeof id);  // before 4.4: the type, then ObjData {id, pointer}
    return from_id(id);
}
std::string Variant::text() const { return GodotString(*this).text(); }

ApiState api_update() {
    if (g_state != ApiState::Waiting) return g_state;
    static bool searched = false;
    if (!searched) {
        searched = true;
        const ULONGLONG start = GetTickCount64();
        if (!find_interface()) {
            log("godot: no GDExtension interface in this exe (Godot 3 or 4.0?): the gyro can't reach its cameras");
            return g_state = ApiState::Failed;
        }
        Version v;
        g.get_godot_version(&v);
        log("godot: %s, interface found in %llu ms", v.text ? v.text : "?", GetTickCount64() - start);
        if (v.major != 4) return g_state = ApiState::Failed;
        resolve_types();
    }
    // The engine starts after its first window messages: wait for a scene.
    Object* engine = singleton("Engine");
    if (!engine || !call_object(call_object(engine, "get_main_loop"), "get_root")) return g_state;
    Variant feature = Variant::name("double"), has;
    g_double = call(singleton("OS"), "has_feature", has, {&feature}) && has.boolean();
    return g_state = ApiState::Ready;
}

Object* singleton(const char* name) { return g.global_get_singleton(interned(name)); }
Object* from_id(ObjectId id) { return id ? g.object_get_instance_from_id(id) : nullptr; }
ObjectId id_of(Object* object) { return object ? g.object_get_instance_id(object) : 0; }

bool call(Object* object, const char* method, Variant& result, std::initializer_list<const Variant*> args) {
    result.clear();
    if (!object) return false;
    Variant self = Variant::object(object);
    return call_raw(self.raw(), method, result, args);
}
bool call(Variant& self, const char* method, Variant& result, std::initializer_list<const Variant*> args) {
    return call_raw(self.raw(), method, result, args);
}

std::vector<Variant> items(Variant& array) {
    std::vector<Variant> out;
    Variant count;
    if (!call(array, "size", count)) return out;
    out.resize(size_t(std::max<int64_t>(count.integer(), 0)));
    for (size_t i = 0; i < out.size(); ++i) {
        uint8_t valid = 0, outside = 0;
        g.variant_destroy(out[i].raw());
        g.variant_get_indexed(array.raw(), int64_t(i), out[i].raw(), &valid, &outside);
    }
    return out;
}

Object* call_object(Object* object, const char* method) {
    Variant r;
    return call(object, method, r) ? r.object() : nullptr;
}
int64_t call_int(Object* object, const char* method) {
    Variant r;
    return call(object, method, r) ? r.integer() : 0;
}
std::string call_text(Object* object, const char* method) {
    Variant r;
    return call(object, method, r) && r.type() != Nil ? r.text() : std::string();
}
bool is_class(Object* object, const char* name) {
    Variant argument = Variant::name(name), r;
    return call(object, "is_class", r, {&argument}) && r.boolean();
}
Variant get(Object* object, const Variant& property) {
    Variant r;
    call(object, "get", r, {&property});
    return r;
}
void set(Object* object, const Variant& property, const Variant& value) {
    Variant r;
    call(object, "set", r, {&property, &value});
}

}  // namespace gyro4all::godot
