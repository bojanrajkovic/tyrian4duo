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
#ifndef INTERP_H
#define INTERP_H

#include "SDL.h"

#include <stdbool.h>

// Frame interpolation for displays that refresh faster than the game ticks.
//
// A level ticks about 35 times a second, and each tick draws one picture.
// While a tick is recorded, the drawing functions also append what they drew
// to a list. interp_render replays the list of the latest tick with every
// drawing moved part of the way back to where the tick before drew it, which
// gives a picture for a moment between the two ticks.
//
// Code that writes pixels without a recorded drawing function still shows up:
// interp_sync compares the game's surfaces with a replay of the list and
// records each pixel that differs. Those pixels are replayed where they are,
// so they don't move between ticks, but a replay of a whole tick always equals
// the picture the game drew.

// Who a drawing belongs to. A drawing is matched with the one that has the
// same owner in the tick before.
typedef enum
{
	INTERP_NONE,  // not matched, never moved
	INTERP_BG1,
	INTERP_BG2,
	INTERP_BG3,
	INTERP_ENEMY,
	INTERP_ENEMY_SHOT,
	INTERP_PLAYER_SHOT,
	INTERP_PLAYER,
	INTERP_EXPLOSION,
	INTERP_STAR,
} InterpOwner;

typedef enum
{
	INTERP_OP_CLEAR,
	INTERP_OP_FILL_RECT,
	INTERP_OP_FILTER_SCREEN,
	INTERP_OP_STAR,
	INTERP_OP_BG_ROW,
	INTERP_OP_BG_ROW_BLEND,
	INTERP_OP_SPRITE,
	INTERP_OP_SPRITE_BLEND,
	INTERP_OP_SPRITE_HV_UNSAFE,
	INTERP_OP_SPRITE_HV,
	INTERP_OP_SPRITE_HV_BLEND,
	INTERP_OP_SPRITE_DARK,
	INTERP_OP_SPRITE2,
	INTERP_OP_SPRITE2_CLIP,
	INTERP_OP_SPRITE2_BLEND,
	INTERP_OP_SPRITE2_DARKEN,
	INTERP_OP_SPRITE2_FILTER,
	INTERP_OP_SPRITE2_FILTER_CLIP,
	INTERP_OP_MASK_OUTLINE,
	INTERP_OP_POWER_GAUGE,
	INTERP_OP_PIXELS,  // recorded by interp_sync only
} InterpOp;

extern bool interp_recording;

// Forgets both ticks. Call it before freeing sprite data that a recorded
// drawing may point to.
void interp_reset(void);

void interp_begin_tick(void);
void interp_end_tick(void);

// Sets the owner of the drawings that follow.
void interp_owner(InterpOwner owner, unsigned int index);

// Sets the owner of the drawings that follow, and sets the first drawing's
// position among the owner's drawings to `ordinal`. Use it for a drawing
// that's made separately from the owner's other drawings. Pass a position that
// the other drawings never reach, so that the drawing matches the same drawing
// in the tick before.
void interp_owner_at(InterpOwner owner, unsigned int index, Uint16 ordinal);

// Between these two calls, drawings have no owner. interp_owner_resume
// continues the owner's count of drawings where interp_owner_pause stopped it,
// so each later drawing still matches the same drawing in the tick before.
void interp_owner_pause(void);
void interp_owner_resume(void);

// Says that the drawings that follow really belong `fraction` of a pixel to
// the right of where they're drawn. The background layers follow the ship
// sideways in whole pixels, a fraction of its speed, so they move a pixel on
// some ticks and two on others. With the dropped fraction, a picture between
// two ticks puts a layer where it would be if it moved evenly.
void interp_fraction(float fraction);

// Sets the lead. The pictures between ticks add `x` and `y` pixels to the
// position of the first player's ship and of what's drawn with it. The ship
// still moves from its last position to its new position over the length of a
// tick, so a lead that changes evenly moves the ship evenly.
void interp_lead(float x, float y);

// Records the pixels that changed without a recorded drawing since the last
// call. Calling it after such code keeps those pixels below later drawings.
void interp_sync(void);

void interp_record_slow(InterpOp op, SDL_Surface *surface, int x, int y, const void *data, int a, int b, int c);

// Drawing functions call this first. It records the drawing if a tick is
// being recorded and the surface is one of the two a level draws to.
static inline void interp_record(InterpOp op, SDL_Surface *surface, int x, int y, const void *data, int a, int b, int c)
{
	if (interp_recording)
		interp_record_slow(op, surface, x, y, data, a, b, c);
}

// Draws the playfield as it was `alpha` of the way from the tick before the
// last one (0) to the last one (1). Returns a surface laid out like
// game_screen, or NULL if no tick has been recorded.
SDL_Surface *interp_render(float alpha);

// interp_render_fine's picture is this many times as wide and as tall as
// game_screen.
enum { INTERP_FINE = 4 };

// Draws interp_render's picture INTERP_FINE times as large, with each drawing
// placed to the nearest 1/INTERP_FINE of a pixel. So a layer that scrolls a
// pixel a tick moves on every frame of a display that shows several frames a
// tick. Returns the picture's pixels, one byte a pixel with no padding between
// rows, or NULL if no tick has been recorded.
const Uint8 *interp_render_fine(float alpha);

#endif // INTERP_H
