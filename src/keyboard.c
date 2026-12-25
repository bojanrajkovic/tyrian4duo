/*
 * OpenTyrian: A modern cross-platform port of Tyrian
 * Copyright (C) 2007-2009  The OpenTyrian Development Team
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 */
#include "keyboard.h"

#include "config.h"
#include "joystick.h"
#include "mouse.h"
#include "network.h"
#include "opentyr.h"
#include "video.h"
#include "video_scale.h"

#include "SDL.h"

#ifdef __IPHONEOS__
#include "ios.h"
#include "replay.h"
#endif

#include <stdio.h>

JE_boolean ESCPressed;

JE_boolean newkey, newmouse, keydown, mousedown;
SDL_Scancode lastkey_scan;
SDL_Keymod lastkey_mod;
Uint8 lastmouse_but;
Sint32 lastmouse_x, lastmouse_y;
JE_boolean mouse_pressed[4] = {false, false, false, false};
Sint32 mouse_x, mouse_y;

bool windowHasFocus;

Uint8 keysactive[SDL_NUM_SCANCODES];

bool new_text;
char last_text[SDL_TEXTINPUTEVENT_TEXT_SIZE];

bool mouseRelativeEnabled;

// Relative mouse position in window coordinates.
static Sint32 mouseWindowXRelative;
static Sint32 mouseWindowYRelative;

// The fraction of a screen pixel left over from the last relative position.
static float mouseXRemainder;
static float mouseYRemainder;

void flush_events_buffer(void)
{
	SDL_Event ev;

	while (SDL_PollEvent(&ev));
}

void wait_input(JE_boolean keyboard, JE_boolean mouse, JE_boolean joystick)
{
	service_SDL_events(false);
	while (!((keyboard && keydown) || (mouse && mousedown) || (joystick && joydown)))
	{
		SDL_Delay(SDL_POLL_INTERVAL);
		push_joysticks_as_keyboard();
		service_SDL_events(false);

#ifdef WITH_NETWORK
		if (isNetworkGame)
			network_check();
#endif
	}
}

void wait_noinput(JE_boolean keyboard, JE_boolean mouse, JE_boolean joystick)
{
	service_SDL_events(false);
	while ((keyboard && keydown) || (mouse && mousedown) || (joystick && joydown))
	{
		SDL_Delay(SDL_POLL_INTERVAL);
		poll_joysticks();
		service_SDL_events(false);

#ifdef WITH_NETWORK
		if (isNetworkGame)
			network_check();
#endif
	}
}

#ifdef __IPHONEOS__
// A phone can end the app at any time once it's in the background, without
// telling it, and only gives it time to save while it reports the change. SDL
// calls this during that report.
static int save_on_background(void *userdata, SDL_Event *event)
{
	(void)userdata;

	if (event->type == SDL_APP_DIDENTERBACKGROUND)
	{
		JE_saveConfiguration();
		ios_replay_flush();
	}
	else if (event->type == SDL_APP_WILLENTERBACKGROUND)
		ios_replay_flush();  // in this state, the user can end the app from the app switcher
	else if (event->type == SDL_APP_DIDENTERFOREGROUND)
		ios_saves_sync();  // another device may have saved while this app was in the background
	return 0;
}
#endif

void init_keyboard(void)
{
	//SDL_EnableKeyRepeat(500, 60); TODO Find if SDL2 has an equivalent.

	newkey = newmouse = false;
	keydown = mousedown = false;

	SDL_ShowCursor(SDL_FALSE);

#if SDL_VERSION_ATLEAST(2, 26, 0)
	SDL_SetHint(SDL_HINT_MOUSE_RELATIVE_SYSTEM_SCALE, "1");
#endif

	// SDL starts with text input on, and then brings the screen keyboard up
	// every time the window gains focus.
	screenKeyboardShow(false);

#ifdef __IPHONEOS__
	SDL_AddEventWatch(save_on_background, NULL);
#endif
}

#ifdef __IPHONEOS__
static bool screen_keyboard_wanted;
#endif

void screenKeyboardShow(bool show)
{
#ifdef __IPHONEOS__
	screen_keyboard_wanted = show;

	// With this hint on, SDL also brings the keyboard up by itself whenever
	// the system reports one that the game didn't ask for, as it can when
	// the app comes back from the background. So it's on only for this call.
	SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "1");
	if (show)
		SDL_StartTextInput();
	else
		SDL_StopTextInput();
	SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "0");
#else
	(void)show;
#endif
}

void mouseSetRelative(bool enable)
{
	SDL_SetRelativeMouseMode(enable && windowHasFocus);

	mouseRelativeEnabled = enable;

	mouseWindowXRelative = 0;
	mouseWindowYRelative = 0;
	mouseXRemainder = 0;
	mouseYRemainder = 0;
}

JE_word JE_mousePosition(JE_word *mouseX, JE_word *mouseY)
{
	service_SDL_events(false);
	*mouseX = mouse_x;
	*mouseY = mouse_y;
	return mousedown ? lastmouse_but : 0;
}

void mouseGetRelativePosition(Sint32 *const out_x, Sint32 *const out_y)
{
	service_SDL_events(false);

	// Report whole screen pixels and carry the fraction over. Dropping it
	// makes slow motion, such as a finger drag, fall behind the pointer.
	float x = mouseWindowXRelative, y = mouseWindowYRelative;
	scaleWindowDistanceToScreen(&x, &y);
	x += mouseXRemainder;
	y += mouseYRemainder;
	*out_x = (Sint32)x;
	*out_y = (Sint32)y;
	mouseXRemainder = x - *out_x;
	mouseYRemainder = y - *out_y;

	mouseWindowXRelative = 0;
	mouseWindowYRelative = 0;
}

#ifdef __TVOS__
// SDL reports the Siri Remote's buttons as keys. A level checks its keys once
// a tick and misses a press whose release arrives before the next check. So
// service_SDL_events leaves a released key set in keysactive until its press
// is SHORTEST_KEY_PRESS_MS old. ios/touch.c delays the touch buttons' key
// releases too.
// shortcut: when a tick is longer than SHORTEST_KEY_PRESS_MS, a level can
// still miss a quick press. If a level drops presses at a slow game speed,
// also hold the release until the next tick has checked the keys, as
// touch.c does.
enum { SHORTEST_KEY_PRESS_MS = 60 };
static Uint32 key_press_time[SDL_NUM_SCANCODES];
static SDL_Scancode late_releases[8];
static int late_release_count;

// Clears each key in late_releases whose press is at least
// SHORTEST_KEY_PRESS_MS old.
static void release_late_keys(void)
{
	for (int i = late_release_count - 1; i >= 0; --i)
	{
		if (SDL_GetTicks() - key_press_time[late_releases[i]] >= SHORTEST_KEY_PRESS_MS)
		{
			keysactive[late_releases[i]] = 0;
			late_releases[i] = late_releases[--late_release_count];
		}
	}
}

// Removes a key from late_releases without releasing it, because the key is
// pressed again.
static void cancel_late_release(SDL_Scancode key)
{
	for (int i = late_release_count - 1; i >= 0; --i)
	{
		if (late_releases[i] == key)
			late_releases[i] = late_releases[--late_release_count];
	}
}
#endif

void service_SDL_events(JE_boolean clear_new)
{
#ifdef __IPHONEOS__
	// A replay reads its input from the recording. Polling iOS for events
	// would take most of a replayed tick's time.
	if (ios_replay_restoring())
		return;
#endif

	SDL_Event ev;

	if (clear_new)
	{
		newkey = false;
		newmouse = false;
		new_text = false;
	}

#ifdef __IPHONEOS__
	ios_touch_poll();
#endif
#ifdef __TVOS__
	release_late_keys();
#endif

	while (SDL_PollEvent(&ev))
	{
		switch (ev.type)
		{
			case SDL_WINDOWEVENT:
				switch (ev.window.event)
				{
				case SDL_WINDOWEVENT_FOCUS_LOST:
					windowHasFocus = false;

					mouseSetRelative(mouseRelativeEnabled);
					break;

				case SDL_WINDOWEVENT_FOCUS_GAINED:
					windowHasFocus = true;

					mouseSetRelative(mouseRelativeEnabled);
#ifdef __IPHONEOS__
					// SDL can't show or hide the keyboard while the app is
					// inactive, as it is under a system alert.
					screenKeyboardShow(screen_keyboard_wanted);
#endif
					break;

				case SDL_WINDOWEVENT_RESIZED:
					video_on_win_resize();
					break;
				}
				break;

			case SDL_KEYDOWN:
				/* <alt><enter> toggle fullscreen */
				if (ev.key.keysym.mod & KMOD_ALT && ev.key.keysym.scancode == SDL_SCANCODE_RETURN)
				{
					toggle_fullscreen();
					break;
				}

#ifdef __TVOS__
				cancel_late_release(ev.key.keysym.scancode);
				key_press_time[ev.key.keysym.scancode] = SDL_GetTicks();
#endif
				keysactive[ev.key.keysym.scancode] = 1;

				newkey = true;
				lastkey_scan = ev.key.keysym.scancode;
				lastkey_mod = ev.key.keysym.mod;
				keydown = true;

				mouseInactive = true;
				return;

			case SDL_KEYUP:
#ifdef __TVOS__
				if (SDL_GetTicks() - key_press_time[ev.key.keysym.scancode] < SHORTEST_KEY_PRESS_MS &&
				    late_release_count < (int)COUNTOF(late_releases))
					late_releases[late_release_count++] = ev.key.keysym.scancode;
				else
#endif
				keysactive[ev.key.keysym.scancode] = 0;
				keydown = false;
				return;

			case SDL_MOUSEMOTION:
				mouse_x = ev.motion.x;
				mouse_y = ev.motion.y;
				mapWindowPointToScreen(&mouse_x, &mouse_y);

				if (mouseRelativeEnabled && windowHasFocus)
				{
					mouseWindowXRelative += ev.motion.xrel;
					mouseWindowYRelative += ev.motion.yrel;
				}

				// Show system mouse pointer if outside screen.
				SDL_ShowCursor(mouse_x < 0 || mouse_x >= vga_width ||
				               mouse_y < 0 || mouse_y >= vga_height ? SDL_TRUE : SDL_FALSE);

#ifndef __IPHONEOS__  // On iOS it stays set, so the game draws no pointer under the finger.
				if (ev.motion.xrel != 0 || ev.motion.yrel != 0)
					mouseInactive = false;
#endif
				break;

			case SDL_MOUSEBUTTONDOWN:
#ifndef __IPHONEOS__
				mouseInactive = false;
#endif

				// fall through
			case SDL_MOUSEBUTTONUP:
				mapWindowPointToScreen(&ev.button.x, &ev.button.y);
				if (ev.type == SDL_MOUSEBUTTONDOWN)
				{
					newmouse = true;
					lastmouse_but = ev.button.button;
					lastmouse_x = ev.button.x;
					lastmouse_y = ev.button.y;
					mousedown = true;
				}
				else
				{
					mousedown = false;
				}

				int whichMB = -1;
				switch (ev.button.button)
				{
					case SDL_BUTTON_LEFT:   whichMB = 0; break;
					case SDL_BUTTON_RIGHT:  whichMB = 1; break;
					case SDL_BUTTON_MIDDLE: whichMB = 2; break;
				}
				if (whichMB < 0)
					break;

				switch (mouseSettings[whichMB])
				{
					case 1: // Fire Main Weapons
						mouse_pressed[0] = mousedown;
						break;
					case 2: // Fire Left Sidekick
						mouse_pressed[1] = mousedown;
						break;
					case 3: // Fire Right Sidekick
						mouse_pressed[2] = mousedown;
						break;
					case 4: // Fire BOTH Sidekicks
						mouse_pressed[1] = mousedown;
						mouse_pressed[2] = mousedown;
						break;
					case 5: // Change Rear Mode
						mouse_pressed[3] = mousedown;
						break;
				}
				break;

#ifdef __IPHONEOS__
			case SDL_FINGERDOWN:
			case SDL_FINGERMOTION:
			case SDL_FINGERUP:
				ios_touch_event(&ev.tfinger);
				break;
#endif

			case SDL_TEXTINPUT:
				SDL_strlcpy(last_text, ev.text.text, COUNTOF(last_text));
				new_text = true;
				break;

			case SDL_TEXTEDITING:
				break;

			case SDL_QUIT:
				/* TODO: Call the cleanup code here. */
				exit(0);
				break;
		}
	}
}

void JE_clearKeyboard(void)
{
	// /!\ Doesn't seems important. I think. D:
}
