// Entry points the engine calls when it's built for iOS.

#ifndef IOS_H
#define IOS_H

#include "SDL.h"

// Sets the SDL hints the app relies on and attaches the window to the app's
// scene. Call after SDL_CreateWindow and before the window is shown.
void ios_init_window(SDL_Window *window);

// Translates a finger event into the mouse and keyboard events the engine
// already handles, and pushes them onto the SDL event queue.
void ios_touch_event(const SDL_TouchFingerEvent *finger);

// Draws the on-screen buttons over the frame the renderer is about to present.
void ios_touch_draw(SDL_Renderer *renderer);

#endif // IOS_H
