// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 gfgerard and the Gyro4All contributors
// Additional permissions under GNU GPL version 3 section 7: see COPYING.md

#include "rdr2_diag.hpp"

#include "log.hpp"
#include "mem.hpp"
#include "writewatch.hpp"

#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <format>

namespace gyro4all::rage {

namespace {

constexpr double kDeg = 180 / 3.14159265358979323846;
constexpr int kMaxEpisodes = 3,  // detailed dumps per camera class and session
               kMaxWatches = 4, kWatchSeconds = 3, kMaxStillLogs = 5;
constexpr size_t kCameraBytes = 0x1000, kDirectorBytes = 0xE00;
constexpr size_t kCopies = 4;           // copies compared per state
constexpr ULONGLONG kKeptMs = 500, kUndoneMs = 250;  // between them
constexpr size_t kMinCopies = 2;
constexpr ULONGLONG kBackMs = 10000;    // how long the kept writes after an episode are waited for

// Other fields of the camera's orientation update and the director (MODLOG 2026-11-03).
constexpr size_t kParentForward = 0x6d0, kPitchMin = 0x828, kPitchMax = 0x82c, kHeadingAdded = 0x860, kPitchAdded = 0x8a4,
                 kHeadingAsked = 0x864, kPitchAsked = 0x868, kAskedFlags = 0x8a8, kModifiers = 0x4c8;
constexpr size_t kRequestHeading = 0xd90, kRequestHeadingRate = 0xd94, kRequestPitch = 0xd98, kRequestPitchRate = 0xd9c,
                 kRequestHeadingSet = 0xda8, kRequestPitchSet = 0xda9;

std::atomic<uintptr_t> g_watched_camera{0};

double wrap180(double degrees) { return std::remainder(degrees, 360.0); }

// As much of an object as can be read, up to `size`.
Bytes copy_of(uintptr_t object, size_t size) {
    Bytes out(size);
    size_t read = 0;
    for (; object && read < size; read += 0x100)
        if (!mem::guarded_copy(out.data() + read, object + read, 0x100)) break;
    out.resize(read);
    return out;
}

template <class T>
std::vector<Bytes> copies(const T& list) {
    return {list.begin(), list.end()};
}

// Several items per line, the rest counted.
template <class T, class Text>
void log_list(const char* what, const std::vector<T>& items, Text text_of) {
    constexpr size_t kPerLine = 8, kMost = 48;
    if (items.empty()) return log("rage: undone writes:   %s: none", what);
    std::string line;
    const size_t shown = std::min(items.size(), kMost);
    for (size_t i = 0; i < shown; ++i) {
        line += (line.empty() ? "" : ", ") + text_of(items[i]);
        if ((i + 1) % kPerLine == 0 || i + 1 == shown) {
            log("rage: undone writes:   %s: %s", what, line.c_str());
            line.clear();
        }
    }
    if (shown < items.size()) log("rage: undone writes:   %s: %zu more left out", what, items.size() - shown);
}

std::string change_text(const Change& c) { return text(c); }
std::string field_text(const ViewField& f) { return std::format("+0x{:x} ({})", f.offset, f.what); }

}  // namespace

void Rdr2Diag::provide_watch() {
    writewatch::provide("cam", [] { return g_watched_camera.load(); });
}

Rdr2Diag::Angles Rdr2Diag::angles(uintptr_t at) const {
    float f[3];
    if (!at || !mem::rd(at, f)) return {};
    const double length = std::sqrt(double(f[0]) * f[0] + double(f[1]) * f[1] + double(f[2]) * f[2]);
    if (!(std::abs(length - 1) < 0.01)) return {};
    return {true, -std::atan2(-f[0], f[1]) * kDeg, std::asin(std::clamp(f[2] / length, -1.0, 1.0)) * kDeg};
}

Rdr2Diag::Views Rdr2Diag::views() const {
    Views v;
    if (camera_) {
        v.front = angles(camera_ + at_.front);
        v.frame = angles(camera_ + at_.frame_forward);
    }
    if (base_) v.rendered = angles(base_ + at_.rendered_forward);
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    v.time = now.QuadPart;
    return v;
}

std::string Rdr2Diag::camera_name(uintptr_t vtable) const {
    if (!vtable) return "none";
    const char* name = "unknown";
    switch (vtable - base_) {
        case 0x339a6c0: name = "third person"; break;
        case 0x3399308: name = "aim"; break;
        case 0x3399c08: name = "binoculars"; break;
        case 0x3396310: name = "first person"; break;
        case 0x3399dc0: name = "cover"; break;
        case 0x3399608: name = "hip fire"; break;
    }
    return std::format("{} ({})", name, mem::module_offset(vtable));
}

void Rdr2Diag::poll(uintptr_t director, uintptr_t camera) {
    uint8_t set[2] = {};
    uint32_t flags = 0;
    if (!director || !camera || !mem::rd(director + kRequestHeadingSet, set)) return;
    ++polls_.all;
    polls_.heading += set[0] != 0;
    polls_.pitch += set[1] != 0;
    if (mem::rd(camera + kAskedFlags, flags)) polls_.camera_flags |= flags;
}

void Rdr2Diag::frame(uintptr_t director, uintptr_t camera, double fov) {
    if (!base_) base_ = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    fov_ = fov;
    director_ = director;
    const uintptr_t vtable = camera ? mem::rdp(camera) : 0;
    if (camera != camera_ || vtable != vtable_) {
        camera_ = camera;
        vtable_ = vtable;
        g_watched_camera = camera;
        before_ = after_ = {};
        if (camera) {
            switches_.push_back({GetTickCount64(), camera, vtable});
            if (switches_.size() > 6) switches_.pop_front();
            if (std::find(logged_classes_.begin(), logged_classes_.end(), vtable) == logged_classes_.end() &&
                logged_classes_.size() < 32) {
                logged_classes_.push_back(vtable);
                log("rage: camera class %s, first time this session, FOV %.1f degrees vertical", camera_name(vtable).c_str(),
                    fov);
            }
        }
    }
    if (phase_ == Phase::Undone) sample();
    else if (phase_ == Phase::Back && GetTickCount64() - phase_since_ > kBackMs) check_back();
}

void Rdr2Diag::before_write() {
    before_ = views();
    after_ = {};
}

void Rdr2Diag::after_write() { after_ = views(); }

void Rdr2Diag::judged(WriteVerdict verdict) {
    if (verdict == WriteVerdict::Kept || verdict == WriteVerdict::KeptAgain) {
        if (verdict == WriteVerdict::KeptAgain) after_end(true);
        steps_.clear();
        note_still_view(views());
        keep_copy();
        return;
    }
    follow_camera_ = 0;
    if (verdict == WriteVerdict::Ended) return after_end(false);
    if (phase_ == Phase::Undone) return;  // a probe write
    if (before_.time && after_.time) {
        if (steps_.size() >= 8) steps_.erase(steps_.begin());
        steps_.push_back({before_, after_, views()});
    }
    if (verdict == WriteVerdict::Started) start();
}

Rdr2Diag::Kept* Rdr2Diag::kept_of(uintptr_t vtable) {
    const auto it = std::find_if(kept_.begin(), kept_.end(), [&](const Kept& k) { return k.vtable == vtable; });
    return it == kept_.end() ? nullptr : &*it;
}

// A copy of the camera and the director while writes last, now and then: what an episode is compared with.
void Rdr2Diag::keep_copy() {
    const ULONGLONG now = GetTickCount64();
    if (!camera_ || !director_ || now - last_copy_ < (phase_ == Phase::Back ? kUndoneMs : kKeptMs)) return;
    last_copy_ = now;
    Bytes camera = copy_of(camera_, kCameraBytes), director = copy_of(director_, kDirectorBytes);
    if (phase_ == Phase::Back) {
        if (camera_ == episode_camera_ && vtable_ == episode_vtable_) back_camera_.push_back(camera);
        back_director_.push_back(director);
        if (back_director_.size() >= kCopies) check_back();
    }
    Kept* kept = kept_of(vtable_);
    if (!kept) {
        if (kept_.size() >= 8) kept_.erase(kept_.begin());
        kept_.push_back({vtable_, camera_});
        kept = &kept_.back();
    }
    if (kept->camera != camera_) {
        if (kept->copies.size() >= kMinCopies) {
            kept->last_camera = kept->camera;
            kept->last_copies = std::move(kept->copies);
        }
        kept->camera = camera_;
        kept->copies.clear();
    }
    kept->copies.push_back(std::move(camera));
    if (kept->copies.size() > kCopies) kept->copies.pop_front();
    kept_director_.push_back(std::move(director));
    if (kept_director_.size() > kCopies) kept_director_.pop_front();
    kept_polls_ = polls_;
    polls_ = {};
}

// The writes last in the angles the gyro turns, but the picture doesn't follow them: the stick fallback can't see that
// (it reads the same angles), so it is only logged.
void Rdr2Diag::note_still_view(const Views& now) {
    const ULONGLONG tick = GetTickCount64();
    const Angles& turned = now.front.ok ? now.front : now.frame;
    const Angles& last = follow_last_.front.ok ? follow_last_.front : follow_last_.frame;
    if (!turned.ok || !now.rendered.ok) {
        follow_camera_ = 0;
        return;
    }
    if (follow_camera_ != camera_ || now.front.ok != follow_last_.front.ok) {
        follow_camera_ = camera_;
        follow_since_ = tick;
        turned_ = rendered_ = 0;
    } else {
        turned_ += wrap180(turned.yaw - last.yaw);
        rendered_ += wrap180(now.rendered.yaw - follow_last_.rendered.yaw);
        if (tick - follow_since_ >= 1000) {
            if (std::abs(turned_) >= 10 && std::abs(rendered_) < 0.2 * std::abs(turned_) && still_logged_ != camera_ &&
                still_logs_ < kMaxStillLogs) {
                still_logged_ = camera_;
                ++still_logs_;
                log("rage: the camera keeps the gyro's writes but the picture doesn't follow: %s turned %.1f degrees, the "
                    "rendered view %.1f, in %llu ms; blended from %s; FOV %.1f",
                    camera_name(vtable_).c_str(), turned_, rendered_, tick - follow_since_,
                    camera_name(mem::rdp(mem::rdp(director_ + at_.blend_from))).c_str(), fov_);
            }
            follow_since_ = tick;
            turned_ = rendered_ = 0;
        }
    }
    follow_last_ = now;
}

// The director's requests and what else the orientation update reads, from copies of both.
std::string Rdr2Diag::fields(const Bytes& c, const Bytes& d) const {
    const auto f = [](const Bytes& b, size_t at) { return value_at<float>(b, at); };
    return std::format(
        "director request heading {:.3f} rate {:.3f} set {}, pitch {:.3f} rate {:.3f} set {}; camera asked heading {:.3f} "
        "pitch {:.3f} flags 0x{:x}, added heading {:.3f} pitch {:.3f}, pitch limits {:.3f}..{:.3f}, parent forward "
        "({:.3f} {:.3f} {:.3f}), modifiers 0x{:x}",
        f(d, kRequestHeading), f(d, kRequestHeadingRate), value_at<uint8_t>(d, kRequestHeadingSet), f(d, kRequestPitch),
        f(d, kRequestPitchRate), value_at<uint8_t>(d, kRequestPitchSet), f(c, kHeadingAsked), f(c, kPitchAsked),
        value_at<uint32_t>(c, kAskedFlags), f(c, kHeadingAdded), f(c, kPitchAdded), f(c, kPitchMin), f(c, kPitchMax),
        f(c, kParentForward), f(c, kParentForward + 4), f(c, kParentForward + 8), value_at<uint64_t>(c, kModifiers));
}

void Rdr2Diag::start() {
    phase_ = Phase::None;
    if (!camera_ || !director_) return;
    int& episodes = episodes_[vtable_];
    if (episodes >= kMaxEpisodes) {
        log("rage: undone writes: camera %s, FOV %.1f (details logged %d times for this camera class this session: no more)",
            camera_name(vtable_).c_str(), fov_, kMaxEpisodes);
        return;
    }
    ++episodes;
    const Views now = views();
    const uintptr_t from = mem::rdp(director_ + at_.blend_from);
    log("rage: undone writes: camera %s 0x%llX, turned through its %s; blended from %s; FOV %.1f degrees vertical",
        camera_name(vtable_).c_str(), (unsigned long long)camera_,
        now.front.ok ? "stored front" : "frame (it has no stored front)",
        from == camera_ ? "itself" : camera_name(from ? mem::rdp(from) : 0).c_str(), fov_);
    std::string before;
    const ULONGLONG tick = GetTickCount64();
    for (const Switch& s : switches_)
        before += std::format("{}{} {:.1f} s ago", before.empty() ? "" : ", ", camera_name(s.vtable), double(tick - s.tick) / 1000);
    log("rage: undone writes:   camera switches: %s", before.c_str());
    LARGE_INTEGER freq;
    QueryPerformanceFrequency(&freq);
    const auto one = [](const Angles& a) { return a.ok ? std::format("{:.2f}", a.yaw) : std::string("-"); };
    for (const Step& s : steps_)
        log("rage: undone writes:   yaw before > written > %.1f ms later: front %s > %s > %s, frame %s > %s > %s, rendered "
            "%s > %s > %s",
            double(s.found.time - s.after.time) * 1000 / double(freq.QuadPart), one(s.before.front).c_str(),
            one(s.after.front).c_str(), one(s.found.front).c_str(), one(s.before.frame).c_str(), one(s.after.frame).c_str(),
            one(s.found.frame).c_str(), one(s.before.rendered).c_str(), one(s.after.rendered).c_str(),
            one(s.found.rendered).c_str());

    static int watches = 0;
    if (watches < kMaxWatches) {
        ++watches;
        writewatch::request(std::format("cam+{:x}", now.front.ok ? at_.front : at_.frame_forward).c_str(), kWatchSeconds,
                            now.front.ok ? "the game undid the gyro's writes; the usual update stores the front at exe+0x45bcae"
                                         : "the game undid the gyro's writes to the camera's frame");
    }
    phase_ = Phase::Undone;
    episode_camera_ = camera_;
    episode_vtable_ = vtable_;
    phase_since_ = tick;
    last_sample_ = 0;
    undone_camera_.clear();
    undone_director_.clear();
    camera_changes_.clear();
    director_changes_.clear();
    // The polls since the last copy with kept writes include the undone run's: start over.
    polls_ = {};
    sample();
}

void Rdr2Diag::sample() {
    const ULONGLONG now = GetTickCount64();
    if (camera_ != episode_camera_ || vtable_ != episode_vtable_ || !director_ || undone_camera_.size() >= kCopies ||
        now - last_sample_ < kUndoneMs)
        return;
    last_sample_ = now;
    undone_camera_.push_back(copy_of(camera_, kCameraBytes));
    undone_director_.push_back(copy_of(director_, kDirectorBytes));
    const Views v = views();
    const Angles& a = v.front.ok ? v.front : v.frame;
    if (a.ok) {
        auto camera = view_fields(undone_camera_.back(), -a.yaw / kDeg, a.pitch / kDeg);
        auto director = view_fields(undone_director_.back(), -a.yaw / kDeg, a.pitch / kDeg);
        const bool first = undone_camera_.size() == 1;
        view_camera_ = first ? std::move(camera) : in_both(view_camera_, camera);
        view_director_ = first ? std::move(director) : in_both(view_director_, director);
    }
    if (undone_camera_.size() == kCopies) report();
}

// What tells the undone state from the kept one, once there are enough copies of it.
void Rdr2Diag::report() {
    if (undone_camera_.size() < kMinCopies) {
        log("rage: undone writes:   over too soon to compare the camera's fields");
        return;
    }
    const auto asked = [](const Polls& p) {
        return std::format("heading in {} and pitch in {} of {} polls, camera flags 0x{:x}", p.heading, p.pitch, p.all,
                           p.camera_flags);
    };
    log("rage: undone writes:   now: %s", fields(undone_camera_.back(), undone_director_.back()).c_str());
    const Kept* kept = kept_of(episode_vtable_);
    const bool enough = kept && kept->copies.size() >= kMinCopies;
    const std::vector<Bytes> before = !kept ? std::vector<Bytes>{} : copies(enough ? kept->copies : kept->last_copies);
    if (!before.empty() && !kept_director_.empty())
        log("rage: undone writes:   while kept: %s", fields(before.back(), kept_director_.back()).c_str());
    log("rage: undone writes:   requests to the director now: %s; while kept: %s", asked(polls_).c_str(),
        asked(kept_polls_).c_str());

    if (!before.empty()) {
        const bool same = (enough ? kept->camera : kept->last_camera) == episode_camera_;
        camera_changes_ = stable_changes(before, undone_camera_);
        // Another object of the class: its pointers differ anyway.
        if (!same) std::erase_if(camera_changes_, [](const Change& c) { return c.kind == Change::Kind::Pointer; });
        log_list(same ? "camera fields, kept->undone" : "camera fields, kept (another camera of its class)->undone",
                 camera_changes_, change_text);
    } else {
        log("rage: undone writes:   camera fields: this class hasn't kept the gyro's writes long enough to compare: its "
            "class alone may tell this situation");
    }
    if (kept_director_.size() >= kMinCopies) {
        director_changes_ = stable_changes(copies(kept_director_), undone_director_);
        log_list("director fields, kept->undone", director_changes_, change_text);
    }
    log_list("camera fields that hold the view", view_camera_, field_text);
    log_list("director fields that hold the view", view_director_, field_text);
}

// The episode ended. same_camera: that camera keeps the writes again.
void Rdr2Diag::after_end(bool same_camera) {
    if (phase_ != Phase::Undone) return;
    if (undone_camera_.size() < kCopies) report();
    const ULONGLONG now = GetTickCount64();
    log("rage: undone writes: over after %.1f s: %s; camera now %s", double(now - phase_since_) / 1000,
        same_camera ? "the same camera keeps them again" : "another camera, a menu or a pause", camera_name(vtable_).c_str());
    phase_ = camera_changes_.empty() && director_changes_.empty() ? Phase::None : Phase::Back;
    phase_since_ = now;
    last_copy_ = 0;
    back_camera_.clear();
    back_director_.clear();
}

// Which fields went back with the writes: the best candidates for a condition.
void Rdr2Diag::check_back() {
    phase_ = Phase::None;
    if (back_camera_.size() >= kMinCopies)
        log_list("camera fields back to their kept value", came_back(camera_changes_, back_camera_), change_text);
    if (back_director_.size() >= kMinCopies)
        log_list("director fields back to their kept value", came_back(director_changes_, back_director_), change_text);
    else
        log("rage: undone writes:   too few kept writes afterwards to tell which fields went back");
}

}  // namespace gyro4all::rage
