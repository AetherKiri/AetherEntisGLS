#pragma once

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_video.h>

namespace study::platform::sdl {

inline bool ConfigureImmediatePresentation() {
#if defined(SDL_PLATFORM_IOS)
    // SDL's UIKit driver presents EAGL directly and implements neither swap
    // interval callback. Our WindowFramePacer still limits frames to 60 Hz.
    return SDL_GL_GetCurrentContext() != nullptr;
#else
    // The SDL event thread also services synchronous script/decoder requests.
    // It must not wait for a display-link callback inside SwapWindow (which
    // can stop arriving while Cocoa windows are hidden or occluded).
    if (!SDL_GL_SetSwapInterval(0)) return false;
    int interval = -1;
    if (!SDL_GL_GetSwapInterval(&interval)) return false;
    if (interval != 0) return SDL_SetError("GL driver retained blocking swap interval %d", interval);
    return true;
#endif
}

inline bool IsWindowPresentable(SDL_Window* window) {
    return window && !(SDL_GetWindowFlags(window) &
        (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED));
}

class WindowFramePacer {
    Uint64 nextFrame_ = 0;
    Uint64 idleUntil_ = 0;
    Uint64 lastInput_ = 0;
    unsigned repeats_ = 0;
public:
    void Wake(Uint64 now = SDL_GetTicksNS()) {
        lastInput_ = now;
        // Discard only the idle delay. A burst of input must still observe
        // the normal frame interval.
        idleUntil_ = 0;
        repeats_ = 0;
    }
    void Presented(Uint64 start, bool unchanged, bool motion) {
        if (!unchanged) repeats_ = 0;
        else if (repeats_ < 6) ++repeats_;
        // Only back off after interaction settles. The normal draw loop still
        // services SDL tasks and input before checking the next deadline.
        if (start < lastInput_ || start - lastInput_ < 1500000000ULL) return;
        if (repeats_ >= 6) idleUntil_ = start + 66666666;
        else if (motion) idleUntil_ = start + 33333333;
    }
    bool IsDue(Uint64 now = SDL_GetTicksNS()) {
        if (now < nextFrame_ || now < idleUntil_) return false;
        // Do not catch up missed frames or sleep here: queued main-thread
        // work and input must continue even when a window cannot present.
        nextFrame_ = now + 16666667;
        return true;
    }
};

// The provider and E-mote renderer report work on the SDL presentation thread.
// The window clears these hints for each draw, including multi-window hosts.
struct FrameActivity {
    bool unchanged = false;
    bool motion = false;
};
inline thread_local FrameActivity frameActivity;

} // namespace study::platform::sdl
