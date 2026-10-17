#include <cassert>
#include <cstdio>
#include "core/libraries/videodec/movie_session.h"

int main() {
    Libraries::Videodec2::MovieSession session;
    int boundaries = 0;
    const auto end = [&] { ++boundaries; };
    session.End(end); // Unused decoder deletion.
    session.NotePicture(false); // Delayed/error output is not a picture.
    session.End(end);
    assert(boundaries == 0);
    session.NotePicture(true);
    session.NotePicture(true);
    session.NotePicture(false); // A delayed frame must not erase a live session.
    session.End(end); // Skip/reset.
    session.End(end); // Subsequent delete.
    assert(boundaries == 1);
    session.NotePicture(true); // Decoder reuse starts a new session.
    session.End(end);
    assert(boundaries == 2);
    std::puts("movie session lifecycle: passed");
}
