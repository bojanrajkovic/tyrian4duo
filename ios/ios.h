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

// Gives how far, in game pixels, the steering finger moves the ship this tick.
// With the Steering setting at Drag, the distance is how far the ship moves
// this tick to follow the finger, and the function keeps the rest of the drag
// for later ticks. The limits are how far the ship can go in each direction; a
// drag past one is forgotten. With the setting at Stick, the distance is the
// ship's speed, which increases with the finger's distance from the stick's
// center. Call it once every tick of a level.
void ios_touch_take_drag(int min_x, int max_x, int min_y, int max_y, int *dx, int *dy);

// Returns true while a finger holds the special button, which fires the
// special weapon. The app shows that button when the ship has a special
// weapon and the mode button changes the rear weapon's mode. Call it once
// every tick of a level.
bool ios_touch_special_held(void);

// Returns true while one of the touch buttons shows the special weapon.
bool ios_touch_shows_special(void);

// Returns true while the steering finger fires the main weapons. With the
// Steering setting at Drag, a tap on the fire button turns them off, and the
// finger then moves the ship without firing. With the setting at Stick, the
// finger never fires them, and the fire button presses the fire key instead.
// Always returns true while the app hides the fire button. Call it once every
// tick of a level.
bool ios_touch_fire_on(void);

// Turns the main weapons back on. Call it when a level starts.
void ios_touch_level_started(void);

// Computes the lead for a picture shown between two ticks. The lead is how far
// the picture draws the ship from where it would otherwise be, so that the
// ship is under the finger. `back` is the fraction, from 1 down to 0, of the
// latest tick's movement that the picture hasn't shown yet. The lead is in
// game pixels and in the directions ios_touch_take_drag uses. It's zero while
// no tick is taking the drag, such as when the level is paused.
void ios_touch_lead(float back, float *lead_x, float *lead_y);

// What the finger did on the battlefield of the Destruct minigame since the
// last tick. Distances and positions are in game pixels.
typedef struct
{
	bool resting;        // a finger is down and has stayed still for a moment
	bool dragging;       // a finger is down and has moved far enough to be a drag
	float dx, dy;        // how far the finger dragged
	bool drag_began_up;  // a drag began, and the finger moved up more than sideways
	bool drag_ended;     // the finger lifted after a drag
	bool tapped;         // the finger lifted without dragging
	int x, y;            // the finger's position when it rests or taps
	bool second_tapped;  // a second finger came down while the first was down
} IosSwipe;

// Tells the touch code that a Destruct battle has started (`running` is true)
// or that the player has gone back to the menus (`running` is false). During a
// battle, the app shows the menu and weapon buttons, and it reads a finger
// anywhere else as a swipe instead of as mouse input.
void ios_touch_battle(bool running);

// Returns what the finger did since the last call. Call it once every tick of
// a battle.
IosSwipe ios_touch_take_swipe(void);

// Sets the weapon name and the sprite that the weapon button shows. `sprite` is
// an index into the Destruct sprite sheet. The button is dim while `ready` is
// false. `name` must stay valid until the battle ends.
void ios_touch_show_weapon(const char *name, unsigned int sprite, bool ready);

// Finds the app's iCloud Drive folder and brings the save file into agreement
// with the copy there. Call it once, before the game first reads the save
// file. Without iCloud, this function and ios_saves_sync leave the save file as
// it is.
void ios_saves_start(void);

// Brings the save file and its copy in iCloud Drive into agreement. The file
// that changed since they last agreed replaces the other, apart from the LAST
// LEVEL saves. The save file keeps its own LAST LEVEL saves, and those in the
// copy stay empty. If the copy replaces the save file, this function loads the
// game's save slots again. Call it after the game writes the save file and
// when the app returns to the foreground.
void ios_saves_sync(void);

// Sets the renderer's scale, the number of pixels it draws in a point, to the
// scale of the window's screen. SDL sets the scale once, from the screen
// that's on when SDL creates the renderer. iPhone Duo's two screens have
// different scales, so without this function the renderer draws at the other
// screen's resolution after a fold or an unfold. Call it before reading the
// renderer's output size.
void ios_match_screen_scale(SDL_Window *window);

// Translates a finger event into the mouse and keyboard events the engine
// already handles, and pushes them onto the SDL event queue.
void ios_touch_event(const SDL_TouchFingerEvent *finger);

// Releases the mouse button for a finger that has lifted, once the press is
// old enough for every menu to have read it. Call it each time the game is
// about to read its events.
void ios_touch_poll(void);

// Gives the widths, in points, of the window's edges that the sensor housing,
// rounded corners, or home indicator cover, and returns the number of pixels
// in a point.
float ios_window_edges(SDL_Window *window, float *top, float *left, float *bottom, float *right);

// Asks the player for a line of text in a system popup, and returns when the
// player answers. `message` is a second line under the title, or NULL. The
// popup's text field starts with the contents of `text`. When the player
// accepts, the function writes the player's text to `text`, converted to
// ASCII and truncated to `size - 1` characters, and returns true. If the
// player cancels, it returns false and leaves `text` unchanged.
bool ios_ask_text(const char *title, const char *message, char *text, size_t size);

// Lays the buttons out around the picture. `picture` is the rectangle where
// the window shows the game's screen. `output_w` and `output_h` are the
// window's size in the renderer's output pixels.
void ios_layout(const SDL_Rect *picture, int output_w, int output_h);

// Draws the on-screen buttons over the frame the renderer is about to present.
void ios_touch_draw(SDL_Renderer *renderer);

// Restarts the drag from the steering finger's current position, so that the
// ship stays where it is until the finger moves again. Call it when a level
// resumes after the countdown that follows a pause. Otherwise the first tick
// moves the ship by the distance that the finger moved during the countdown.
void ios_touch_restart_drag(void);

typedef enum
{
	IOS_HAPTIC_PICKUP,     // the ship picked something up
	IOS_HAPTIC_HULL_HIT,   // a hit got through the shield and reduced the armor
	IOS_HAPTIC_SHIP_LOST,  // a hit destroyed the ship
} IosHaptic;

// Plays the haptic for an event in a level when the Haptics setting is on. It
// returns early in a demo and while the app replays a level. iOS ignores the
// call on a device without a haptic engine. The tvOS app defines ios_haptic as
// an empty function, because an Apple TV doesn't have a haptic engine.
#ifdef __TVOS__
static inline void ios_haptic(IosHaptic haptic) { (void)haptic; }
#else
void ios_haptic(IosHaptic haptic);
#endif

#endif // IOS_H
