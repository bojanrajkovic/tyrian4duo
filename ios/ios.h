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

// Makes SDL's view fill the app's scene, which SDL doesn't do when the scene
// changes size. Gives the widths, in points, of the window's edges that the
// sensor housing, rounded corners, or home indicator cover, and returns the
// number of pixels in a point.
float ios_fit_window(SDL_Window *window, float *top, float *left, float *bottom, float *right);

// Moves the picture to where it belongs in a window of the given size, in
// pixels, and lays the buttons out around it. In a tall window the picture
// goes to the top, which leaves the rest for thumbs.
void ios_layout(SDL_Rect *picture, int output_w, int output_h);

// Draws the on-screen buttons over the frame the renderer is about to present.
void ios_touch_draw(SDL_Renderer *renderer);

#endif // IOS_H
