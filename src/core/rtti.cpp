// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#include "rtti.hpp"

#include "mem.hpp"

#include <windows.h>

#include <cstring>

namespace gyro4all::rtti {

namespace {

// MSVC's RTTI layout. x64: the complete object locator (signature 1) holds image-relative offsets (RVAs); x86: it holds
// plain addresses (signature 0). Both: the vtable's slot -1 points to it, and a TypeDescriptor is {vtable, spare, name}.
constexpr size_t kPtr = sizeof(void*);
#if defined(_M_X64)
constexpr uint32_t kColSignature = 1;
#else
constexpr uint32_t kColSignature = 0;
#endif
constexpr uintptr_t kTypeName = 2 * kPtr;  // the name's offset in a TypeDescriptor

// The complete object locator's reference to a TypeDescriptor (its fourth field) as an address.
uintptr_t type_address(uint32_t field) {
#if defined(_M_X64)
    return reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)) + field;
#else
    return field;
#endif
}

// Every aligned position of `what` in the image's data sections.
template <class F>
void find_in_data(const Image& im, const void* what, size_t n, size_t align, F&& found) {
    for (const auto& [b, e] : im.data)
        for (uintptr_t p = b; p + n <= e; p += align)
            if (std::memcmp(reinterpret_cast<const void*>(p), what, n) == 0 && !found(p)) return;
}

}  // namespace

Image exe_image() { return module_image(GetModuleHandleW(nullptr)); }

Image module_image(const void* module) {
    Image im;
    im.base = reinterpret_cast<uintptr_t>(module);
    if (!im.base) return im;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(im.base);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(im.base + dos->e_lfanew);
    const IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
    for (WORD i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++s)
        if (!(s->Characteristics & IMAGE_SCN_MEM_EXECUTE))
            im.data.push_back({im.base + s->VirtualAddress, im.base + s->VirtualAddress + s->Misc.VirtualSize});
    return im;
}

uintptr_t vtable(const Image& im, const char* rtti_name, uint32_t offset) {
    const size_t len = std::strlen(rtti_name) + 1;
    uintptr_t type = 0;  // the TypeDescriptor: {vtable, spare, name}
    find_in_data(im, rtti_name, len, 1, [&](uintptr_t p) {
        type = p - kTypeName;
        return false;
    });
    if (!type) return 0;
#if defined(_M_X64)
    const uint32_t type_ref = uint32_t(type - im.base);
#else
    const uint32_t type_ref = uint32_t(type);
#endif
    uintptr_t found = 0;
    find_in_data(im, &type_ref, 4, 4, [&](uintptr_t p) {
        const auto* col = reinterpret_cast<const uint32_t*>(p - 0xC);  // {signature, offset, cd offset, type, ...}
        if (col[0] != kColSignature || col[1] != offset) return true;
        const uintptr_t col_va = p - 0xC;
        find_in_data(im, &col_va, kPtr, kPtr, [&](uintptr_t q) {
            found = q + kPtr;
            return false;
        });
        return found == 0;
    });
    return found;
}

std::string class_name(uintptr_t obj) {
    uintptr_t vt = 0, col = 0;
    uint32_t sig_type[4] = {};
    if (!mem::rd(obj, vt) || !mem::rd(vt - kPtr, col) || !mem::rd(col, sig_type) || sig_type[0] != kColSignature)
        return "?";
    char name[96] = {};
    if (!mem::guarded_copy(name, type_address(sig_type[3]) + kTypeName, sizeof name - 1)) return "?";
    return name;
}

void* patch_slot(uintptr_t vtable, int slot, void* hook) {
    auto* at = reinterpret_cast<void**>(vtable + uintptr_t(slot) * kPtr);
    void* original = nullptr;
    if (!vtable || !mem::rd(reinterpret_cast<uintptr_t>(at), original) ||
        !mem::in_module(reinterpret_cast<uintptr_t>(original)))
        return nullptr;
    DWORD old = 0;
    if (!VirtualProtect(at, sizeof(void*), PAGE_READWRITE, &old)) return nullptr;
    *at = hook;
    VirtualProtect(at, sizeof(void*), old, &old);
    return original;
}

}  // namespace gyro4all::rtti
