#pragma once

namespace gyro4all {

class MenuChord {
public:
    bool update(bool available, bool any_pressed, bool both_pressed) {
        if (!available) armed_ = false;
        else if (!any_pressed) armed_ = true;
        else if (both_pressed && armed_) {
            armed_ = false;
            return true;
        }
        return false;
    }

private:
    bool armed_ = false;
};

}  // namespace gyro4all
