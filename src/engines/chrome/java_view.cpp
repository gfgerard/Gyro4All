// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#include "java_view.hpp"

#include "log.hpp"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <numbers>

namespace gyro4all::chrome {

namespace {

// The part of JNI used here, by its index in the function table (the JNI specification fixes them), so the build needs
// no JDK.
union Value {
    void* l;
};
template <class F>
F entry(void* object, int index) {
    return reinterpret_cast<F>((*static_cast<void***>(object))[index]);
}

struct Jni {
    void* env;
    void* find_class(const char* n) { return entry<void*(__stdcall*)(void*, const char*)>(env, 6)(env, n); }
    void exception_clear() { entry<void(__stdcall*)(void*)>(env, 17)(env); }
    void* global(void* o) { return entry<void*(__stdcall*)(void*, void*)>(env, 21)(env, o); }
    void drop(void* o) {
        if (o) entry<void(__stdcall*)(void*, void*)>(env, 23)(env, o);
    }
    bool instance_of(void* o, void* c) { return entry<uint8_t(__stdcall*)(void*, void*, void*)>(env, 32)(env, o, c) != 0; }
    void* method(void* c, const char* n, const char* s) {
        return entry<void*(__stdcall*)(void*, void*, const char*, const char*)>(env, 33)(env, c, n, s);
    }
    bool call_bool(void* o, void* m) {
        return entry<uint8_t(__stdcall*)(void*, void*, void*, const Value*)>(env, 39)(env, o, m, nullptr) != 0;
    }
    void call_void(void* o, void* m, const Value* args) {
        entry<void(__stdcall*)(void*, void*, void*, const Value*)>(env, 63)(env, o, m, args);
    }
    void* field(void* c, const char* n, const char* s) {
        return entry<void*(__stdcall*)(void*, void*, const char*, const char*)>(env, 94)(env, c, n, s);
    }
    void* object_field(void* o, void* f) { return entry<void*(__stdcall*)(void*, void*, void*)>(env, 95)(env, o, f); }
    bool bool_field(void* o, void* f) { return entry<uint8_t(__stdcall*)(void*, void*, void*)>(env, 96)(env, o, f) != 0; }
    float float_field(void* o, void* f) { return entry<float(__stdcall*)(void*, void*, void*)>(env, 102)(env, o, f); }
    void set_float(void* o, void* f, float v) {
        entry<void(__stdcall*)(void*, void*, void*, float)>(env, 111)(env, o, f, v);
    }
    void* static_field(void* c, const char* n, const char* s) {
        return entry<void*(__stdcall*)(void*, void*, const char*, const char*)>(env, 144)(env, c, n, s);
    }
    void* static_object(void* c, void* f) { return entry<void*(__stdcall*)(void*, void*, void*)>(env, 145)(env, c, f); }
    bool exception() { return entry<uint8_t(__stdcall*)(void*)>(env, 228)(env) != 0; }
};

constexpr int kJni12 = 0x00010002;
constexpr double kPitchLimit = 85;  // degrees; keeps the vector off the poles (the game's setter has its own limits)

}  // namespace

bool JavaView::start() {
    if (ready_) return true;
    if (failed_) return false;
    const HMODULE jvm = GetModuleHandleW(L"jvm.dll");
    using GetVms = long(__stdcall*)(void**, long, long*);
    const auto get_vms = jvm ? reinterpret_cast<GetVms>(GetProcAddress(jvm, "JNI_GetCreatedJavaVMs")) : nullptr;
    void* vm = nullptr;
    long count = 0;
    if (!get_vms || get_vms(&vm, 1, &count) != 0 || count < 1) return false;  // not started yet
    if (entry<long(__stdcall*)(void*, void**, long)>(vm, 6)(vm, &env_, kJni12) != 0 || !env_) {
        if (errors_ < 1 && ++errors_) log("chrome: the gyro's thread %lu isn't a Java thread", GetCurrentThreadId());
        return false;
    }
    Jni j{env_};
    const auto missing = [&](const char* what) {
        if (j.exception()) j.exception_clear();
        log("chrome: Java %s not found (another build?): no gyro", what);
        failed_ = true;
        return false;
    };
    void* game = j.find_class("LawmanGame");
    if (!game) {  // the classes aren't loaded yet
        j.exception_clear();
        return false;
    }
    void* module = j.find_class("LawmanModuleSingle");
    if (!module) return missing("LawmanModuleSingle");
    void* being = j.find_class("PlayerBeing");
    if (!being) return missing("PlayerBeing");
    void* vector = j.find_class("Vector");
    if (!vector) return missing("Vector");
    game_class_ = j.global(game);
    single_class_ = j.global(module);
    if (!(module_field_ = j.static_field(game, "sm_cActiveGameModule", "LLawmanModule;")))
        return missing("LawmanGame.sm_cActiveGameModule");
    if (!(player_field_ = j.field(module, "MainPlayer", "LPlayerBeing;"))) return missing("MainPlayer");
    if (!(wanted_field_ = j.field(being, "m_vWantedLookDir", "LVector;"))) return missing("m_vWantedLookDir");
    if (!(look_at_field_ = j.field(being, "m_aLookAtTargets", "[LControlObject;"))) return missing("m_aLookAtTargets");
    if (!(zoom_field_ = j.field(being, "m_bZoomNeedsUpdate", "Z"))) return missing("m_bZoomNeedsUpdate");
    if (!(duel_method_ = j.method(module, "IsDuelPrepared", "()Z"))) return missing("IsDuelPrepared");
    if (!(set_method_ = j.method(being, "SetBeingWantedLookDir", "(LVector;)V"))) return missing("SetBeingWantedLookDir");
    const char* const axes[] = {"fX", "fY", "fZ"};
    for (int i = 0; i < 3; ++i)
        if (!(axis_fields_[i] = j.field(vector, axes[i], "F"))) return missing(axes[i]);
    for (void* local : {game, module, being, vector}) j.drop(local);
    log("chrome: Java view found (thread %lu)", GetCurrentThreadId());
    return ready_ = true;
}

JavaView::State JavaView::read() {
    state_ = State::None;
    if (!start()) return state_;
    Jni j{env_};
    void* module = j.static_object(game_class_, module_field_);
    void* player = module && j.instance_of(module, single_class_) ? j.object_field(module, player_field_) : nullptr;
    if (player) {
        // The game itself drops look input during a look-at; a duel aims its own way.
        void* targets = j.object_field(player, look_at_field_);
        const bool waiting = targets || j.bool_field(player, zoom_field_) || j.call_bool(module, duel_method_);
        state_ = waiting ? State::Waiting : State::Play;
        if (void* wanted = j.object_field(player, wanted_field_)) {
            for (int i = 0; i < 3; ++i) look_[i] = j.float_field(wanted, axis_fields_[i]);
            j.drop(wanted);
        }
        j.drop(targets);
    }
    if (j.exception()) {
        j.exception_clear();
        state_ = State::None;
    }
    j.drop(player);
    j.drop(module);
    return state_;
}

bool JavaView::turn(double yaw, double pitch) {
    if (state_ != State::Play) return false;
    Jni j{env_};
    void* module = j.static_object(game_class_, module_field_);
    void* player = module ? j.object_field(module, player_field_) : nullptr;
    void* wanted = player ? j.object_field(player, wanted_field_) : nullptr;
    bool written = false;
    if (wanted) {
        float d[3];
        for (int i = 0; i < 3; ++i) d[i] = j.float_field(wanted, axis_fields_[i]);
        const double length = std::sqrt(double(d[0]) * d[0] + double(d[1]) * d[1] + double(d[2]) * d[2]);
        if (length > 0.5 && length < 2) {
            constexpr double kRad = std::numbers::pi / 180;
            const double a = std::atan2(d[0], d[2]) - yaw * kRad;  // y up, the senses as in Bound in Blood
            const double e = std::clamp(std::asin(std::clamp(d[1] / length, -1.0, 1.0)) + pitch * kRad,
                                        -kPitchLimit * kRad, kPitchLimit * kRad);
            const float turned[3] = {float(length * std::cos(e) * std::sin(a)), float(length * std::sin(e)),
                                     float(length * std::cos(e) * std::cos(a))};
            for (int i = 0; i < 3; ++i) j.set_float(wanted, axis_fields_[i], turned[i]);
            const Value argument{wanted};
            j.call_void(player, set_method_, &argument);
            written = true;
        }
    }
    if (j.exception()) {
        j.exception_clear();
        if (errors_ < 20 && ++errors_) log("chrome: the game's look setter threw");
        written = false;
    }
    j.drop(wanted);
    j.drop(player);
    j.drop(module);
    return written;
}

std::string JavaView::status() const {
    if (state_ == State::None) return "view=none (no Java player)";
    return std::format("view={} PlayerBeing look={:.3f},{:.3f},{:.3f}",
                       state_ == State::Play ? "default" : "none (look-at or duel)", look_[0], look_[1], look_[2]);
}

}  // namespace gyro4all::chrome
