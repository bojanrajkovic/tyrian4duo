// Entry points the engine calls when it's built for iOS.

#ifndef IOS_H
#define IOS_H

#include "video.h"

#include "SDL.h"

#include <stdbool.h>

// Sets the SDL hints the app relies on and attaches the window to the app's
// scene. Call after SDL_CreateWindow and before the window is shown.
void ios_init_window(SDL_Window *window);

// Waits for the display's next refresh and gives the time, in seconds, at which
// a frame drawn now will be shown. Returns false if the display isn't
// refreshing, as when the app is in the background.
bool ios_wait_frame(double *time);

// Gives how far, in game pixels, the ship should move this tick to follow the
// finger that drags it, and keeps what's left for later ticks. The limits are
// how far the ship can go in each direction; a drag past one is forgotten.
// Call it once every tick of a level.
void ios_touch_take_drag(int min_x, int max_x, int min_y, int max_y, int *dx, int *dy);

// Computes the two offsets used to draw the ship under the finger in the
// pictures shown between two ticks. `moved` is how far the latest tick moved
// the ship for the drag, and `ahead` is how far the finger has gone since the
// position that tick read. Both offsets are in game pixels and in the
// directions ios_touch_take_drag uses. All four outputs are zero while no
// tick is taking the drag, such as when the level is paused.
void ios_touch_lead(float *ahead_x, float *ahead_y, float *moved_x, float *moved_y);

// Translates a finger event into the mouse and keyboard events the engine
// already handles, and pushes them onto the SDL event queue.
void ios_touch_event(const SDL_TouchFingerEvent *finger);

// Releases the mouse button for a finger that has lifted, once the press is
// old enough for every menu to have read it. Call it each time the game is
// about to read its events.
void ios_touch_poll(void);

// Makes SDL's view fill the app's scene. SDL sizes the view from the screen,
// but a scene can be smaller than the screen or turned the other way. Call it
// before asking the renderer for its output size.
void ios_fit_view(SDL_Window *window);

// Gives the widths, in points, of the window's edges that the sensor housing,
// rounded corners, or home indicator cover, and returns the number of pixels
// in a point. Also gives the height, in points, of the part of the window
// that the screen keyboard covers.
float ios_window_edges(SDL_Window *window, float *top, float *left, float *bottom, float *right, float *keyboard);

// Moves the picture to where it belongs in a window of the given size, in
// pixels, and lays the buttons out around it. In a tall window the picture
// goes to the top, which leaves the rest for thumbs.
int ios_layout(VideoPiece pieces[VIDEO_MAX_PIECES], int output_w, int output_h);

// Draws the on-screen buttons over the frame the renderer is about to present.
void ios_touch_draw(SDL_Renderer *renderer);

#endif // IOS_H
