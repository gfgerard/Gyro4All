// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// Godot 4.1+ through the engine's own GDExtension C interface (gdextension_interface.h, MIT), taken from the running exe:
// every export template registers its interface functions by name in one function, as pairs of references (name, function),
// whatever compiler built it. No file is added to the game's project and nothing depends on a version's memory layout:
// the scene tree, nodes and the scripts' variables are read with the methods a script would call. Game thread only.
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace gyro4all::godot {

using Object = void;       // a Godot Object*, good for this frame only: keep its instance id instead
using ObjectId = uint64_t;

// Variant::Type of every Godot 4 version.
enum Type : int { Nil = 0, Bool = 1, Int = 2, Float = 3, String = 4, Vector2 = 5, Vector3 = 9, Transform3D = 18,
                  StringName = 21, NodePath = 22, ObjectType = 24 };

struct Vec3 {
    double x = 0, y = 0, z = 0;
};

class Variant {
public:
    Variant();  // nil
    ~Variant();
    Variant(const Variant& other);
    Variant& operator=(const Variant& other);
    static Variant of(int64_t value);
    static Variant of(double value);
    static Variant of(const Vec3& value);          // Vector3
    static Variant vector2(double x, double y);
    static Variant object(Object* value);
    static Variant name(const std::string& text);  // StringName
    static Variant path(const std::string& text);  // NodePath

    int type() const;
    bool boolean() const;
    int64_t integer() const;            // Int or Bool, else 0
    bool number(double& value) const;   // Float or Int
    bool vector(Vec3& value) const;     // Vector3, or Vector2 with z 0
    bool basis(Vec3 (&rows)[3]) const;  // a Transform3D's
    Object* object() const;             // null when it isn't one, or it was freed
    std::string text() const;           // as Godot prints it (UTF-8)

    void* raw() { return bytes_; }
    const void* raw() const { return bytes_; }
    void clear();

private:
    // 24 bytes, 40 in a double-precision build.
    alignas(16) uint8_t bytes_[64];
};

enum class ApiState { Waiting, Ready, Failed };
// Once per frame until Ready or Failed (no interface in this exe: Godot 3 or 4.0). Logs the version.
ApiState api_update();

Object* singleton(const char* name);
Object* from_id(ObjectId id);  // null once it was freed
ObjectId id_of(Object* object);

// object.method(args...). False when the call failed (no such method, wrong arguments); result is nil then.
bool call(Object* object, const char* method, Variant& result, std::initializer_list<const Variant*> args = {});
// The same on a value (Dictionary.get()).
bool call(Variant& self, const char* method, Variant& result, std::initializer_list<const Variant*> args = {});

std::vector<Variant> items(Variant& array);  // Array.get() only exists in later versions

// Shorthands: nil, null or 0 when the call fails.
Object* call_object(Object* object, const char* method);
int64_t call_int(Object* object, const char* method);
std::string call_text(Object* object, const char* method);
bool is_class(Object* object, const char* name);
Variant get(Object* object, const Variant& property);
void set(Object* object, const Variant& property, const Variant& value);

}  // namespace gyro4all::godot
