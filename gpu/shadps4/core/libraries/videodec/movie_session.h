// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace Libraries::Videodec2 {

// Only a decoder which produced pictures owns a movie-to-scene boundary.
// Reset followed by delete must not publish the same session twice.
class MovieSession {
public:
    void NotePicture(bool valid) { pending |= valid; }

    template <typename Handoff>
    void End(Handoff&& handoff) {
        if (pending) {
            pending = false;
            handoff();
        }
    }

private:
    bool pending = false;
};

} // namespace Libraries::Videodec2
