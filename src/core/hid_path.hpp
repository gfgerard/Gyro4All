// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#pragma once
// HID device paths and IDs as text (no system access, unit-tested).
#include <cstdio>
#include <cwchar>
#include <cwctype>
#include <iterator>
#include <string>

namespace gyro4all::hid {

// The last four hex digits after "VID" / "PID" (key, the same case as id) and one separator ('_' or '&'): "VID_057E"
// (USB), "VID&0002057E" (Bluetooth). -1 if absent.
inline int hex_after(const std::wstring& id, const wchar_t* key) {
    const size_t at = id.find(key);
    if (at == std::wstring::npos || at + 4 >= id.size() || (id[at + 3] != L'_' && id[at + 3] != L'&')) return -1;
    size_t end = at + 4;
    while (end < id.size() && std::iswxdigit(id[end])) ++end;
    if (end - (at + 4) < 4) return -1;
    return int(std::wcstoul(id.substr(end - 4, 4).c_str(), nullptr, 16));
}

// A HID interface path (\\?\hid#<hardware id>#<instance>#<class>) with the hardware id of an XInput device's HID
// interface ("vid_xxxx&pid_xxxx&ig_00", also for Bluetooth ones); vendor and product are the path's. Empty if it isn't
// one, or if it is an XInput device's already.
inline std::wstring as_xinput_path(const std::wstring& path, int& vendor, int& product) {
    static constexpr wchar_t kStart[] = L"\\\\?\\hid#";
    constexpr size_t kLen = std::size(kStart) - 1;
    std::wstring lower = path;
    for (wchar_t& c : lower) c = wchar_t(std::towlower(c));
    if (lower.compare(0, kLen, kStart) != 0) return {};
    const size_t instance = lower.find(L'#', kLen);
    if (instance == std::wstring::npos) return {};
    const std::wstring id = lower.substr(kLen, instance - kLen);
    vendor = hex_after(id, L"vid");
    product = hex_after(id, L"pid");
    if (vendor < 0 || product < 0 || id.find(L"ig_") != std::wstring::npos) return {};
    wchar_t shown[32];
    std::swprintf(shown, std::size(shown), L"vid_%04x&pid_%04x&ig_00", vendor, product);
    return kStart + (shown + path.substr(instance));
}

}  // namespace gyro4all::hid
