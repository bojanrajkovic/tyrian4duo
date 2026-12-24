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
#ifndef KEYBOARD_H
#define KEYBOARD_H

#include "opentyr.h"

#include "SDL.h"

#include <stdbool.h>

#define SDL_POLL_INTERVAL 10

extern JE_boolean ESCPressed;
extern JE_boolean newkey, newmouse, keydown, mousedown;
extern SDL_Scancode lastkey_scan;
extern SDL_Keymod lastkey_mod;
extern Uint8 lastmouse_but;
extern Sint32 lastmouse_x, lastmouse_y;
extern JE_boolean mouse_pressed[4];
extern Sint32 mouse_x, mouse_y;
extern Uint8 keysactive[SDL_NUM_SCANCODES];

extern bool windowHasFocus;

extern bool new_text;
extern char last_text[SDL_TEXTINPUTEVENT_TEXT_SIZE];

void flush_events_buffer(void);
void wait_input(JE_boolean keyboard, JE_boolean mouse, JE_boolean joystick);
void wait_noinput(JE_boolean keyboard, JE_boolean mouse, JE_boolean joystick);
void init_keyboard(void);
extern bool mouseRelativeEnabled;  // true while a level is being played
void mouseSetRelative(bool enable);

// Shows or hides the screen keyboard on a platform that has one. Typed text
// arrives there only while the keyboard is shown; other platforms deliver it
// all the time.
void screenKeyboardShow(bool show);
JE_word JE_mousePosition(JE_word *mouseX, JE_word *mouseY);
void mouseGetRelativePosition(Sint32 *out_x, Sint32 *out_y);

void service_SDL_events(JE_boolean clear_new);

void sleep_game(void);

void JE_clearKeyboard(void);

#endif /* KEYBOARD_H */
