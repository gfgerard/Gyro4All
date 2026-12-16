// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// A per-thread value (a flag or a nesting depth) for code that runs on any of the game's threads, the hooks above all.
// C++ thread_local in a DLL reads the thread's implicit TLS array (TEB ThreadLocalStoragePointer), which the loader
// only sets up for threads it ran the thread attach for: a thread created with THREAD_CREATE_FLAGS_SKIP_THREAD_ATTACH
// (Max Payne 3's Steam build has some) has none, and the first thread_local read there crashes. A TlsAlloc slot lives
// in the TEB itself and reads as zero on every thread until set. The slot is never freed: values only live while
// Gyro4All is loaded, which is the whole process.
#include <windows.h>

#include <cstring>
#include <type_traits>

namespace gyro4all {

template <class T>
class ThreadValue {
    static_assert(std::is_trivially_copyable_v<T> && sizeof(T) <= sizeof(void*), "ThreadValue holds small scalars");

public:
    ThreadValue() : slot_(TlsAlloc()) {}
    ThreadValue(const ThreadValue&) = delete;
    ThreadValue& operator=(const ThreadValue&) = delete;

    // TlsGetValue clears the last error on success: hooks must leave the caller's error untouched.
    T get() const {
        if (slot_ == TLS_OUT_OF_INDEXES) return T{};
        const DWORD error = GetLastError();
        void* raw = TlsGetValue(slot_);
        SetLastError(error);
        T value{};
        std::memcpy(&value, &raw, sizeof(T));
        return value;
    }
    void set(T value) {
        if (slot_ == TLS_OUT_OF_INDEXES) return;
        void* raw = nullptr;
        std::memcpy(&raw, &value, sizeof(T));
        const DWORD error = GetLastError();
        TlsSetValue(slot_, raw);
        SetLastError(error);
    }

    operator T() const { return get(); }
    ThreadValue& operator=(T value) {
        set(value);
        return *this;
    }
    T operator++() {
        set(T(get() + 1));
        return get();
    }
    T operator--() {
        set(T(get() - 1));
        return get();
    }
    T operator++(int) {
        const T old = get();
        set(T(old + 1));
        return old;
    }
    T operator--(int) {
        const T old = get();
        set(T(old - 1));
        return old;
    }

private:
    DWORD slot_;
};

}  // namespace gyro4all
