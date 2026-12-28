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
#include "interp.h"

#include "backgrnd.h"
#include "opentyr.h"
#include "sprite.h"
#include "varz.h"
#include "vga256d.h"
#include "video.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum
{
	SURFACE_COUNT = 2,  // game_screen and VGAScreen2
	SURFACE_BYTES = vga_width * vga_height,

	MAX_DRAWINGS = 4096,
	PIXEL_RUN_BYTES = 512 * 1024,
	MATCH_SLOTS = 8192,  // power of two, at least twice MAX_DRAWINGS

	// A drawing that moved farther than this in one tick belongs to something
	// new that reused the owner's slot, so it isn't moved back.
	MAX_SHIFT = 40,

	FINE = INTERP_FINE,
	FINE_WIDTH = vga_width * FINE,
	FINE_HEIGHT = vga_height * FINE,
};

typedef struct
{
	Uint8 op;
	Uint8 surface;
	Uint16 ordinal;  // position among the drawings of the same owner
	Uint32 owner;    // InterpOwner << 16 | index, 0 for none
	Sint16 x, y;
	float fraction;  // of a pixel, to add to x
	const void *data;
	int a, b, c;
} Drawing;

typedef struct
{
	bool complete;
	bool truncated;  // ran out of room for pixel runs; can't be replayed
	int count;
	Drawing drawings[MAX_DRAWINGS];

	Uint8 start[SURFACE_COUNT][SURFACE_BYTES];  // the surfaces when the tick began

	size_t pixel_run_bytes;
	Uint8 pixel_runs[PIXEL_RUN_BYTES];

	Uint16 match[MATCH_SLOTS];  // drawing index + 1 by owner and ordinal, 0 for empty
} Tick;

bool interp_recording = false;

static Tick ticks[2];
static Tick *cur = &ticks[0], *prev = &ticks[1];

static unsigned int rendered;  // calls to interp_render, for the self-check
static int synced;  // drawings of cur already replayed onto the shadows
static Uint32 owner;
static Uint16 ordinal;
static float fraction;

// The shadows hold a replay of the tick so far, to compare the game's surfaces
// against. interp_render draws into the scratch surfaces.
static SDL_Surface *shadow[SURFACE_COUNT], *scratch[SURFACE_COUNT];

// interp_render_fine draws into the fine surfaces, which are FINE times as
// large as the game's. The view is a surface of the game's size. Before each
// drawing, draw_fine copies every FINE-th pixel of a fine surface into the
// view, starting at the drawing's offset within a pixel.
static Uint8 fine[SURFACE_COUNT][FINE_WIDTH * FINE_HEIGHT];
static SDL_Surface *view;
static Uint8 view_before[SURFACE_BYTES];

static SDL_Surface *real_surface(int i)
{
	return i == 0 ? game_screen : VGAScreen2;
}

static void create_surfaces(void)
{
	if (shadow[0] != NULL)
		return;

	for (int i = 0; i < SURFACE_COUNT; ++i)
	{
		shadow[i] = SDL_CreateRGBSurface(0, vga_width, vga_height, 8, 0, 0, 0, 0);
		scratch[i] = SDL_CreateRGBSurface(0, vga_width, vga_height, 8, 0, 0, 0, 0);
		if (shadow[i] == NULL || scratch[i] == NULL || shadow[i]->pitch != vga_width || real_surface(i)->pitch != vga_width)
		{
			fprintf(stderr, "error: failed to create interpolation surfaces: %s\n", SDL_GetError());
			exit(EXIT_FAILURE);
		}
	}

	view = SDL_CreateRGBSurface(0, vga_width, vga_height, 8, 0, 0, 0, 0);
	if (view == NULL || view->pitch != vga_width)
	{
		fprintf(stderr, "error: failed to create interpolation surfaces: %s\n", SDL_GetError());
		exit(EXIT_FAILURE);
	}
}

static unsigned int match_slot(Uint32 owner, Uint16 ordinal)
{
	return (owner * 2654435761u + ordinal * 40503u) >> 8 & (MATCH_SLOTS - 1);
}

static const Drawing *find_match(const Tick *tick, const Drawing *drawing)
{
	for (unsigned int slot = match_slot(drawing->owner, drawing->ordinal); tick->match[slot] != 0; slot = (slot + 1) & (MATCH_SLOTS - 1))
	{
		const Drawing *candidate = &tick->drawings[tick->match[slot] - 1];
		// The drawing calls may differ: an enemy that's hit is drawn with
		// another one for a tick.
		if (candidate->owner == drawing->owner && candidate->ordinal == drawing->ordinal)
			return candidate;
	}
	return NULL;
}

static void build_matches(Tick *tick)
{
	memset(tick->match, 0, sizeof(tick->match));

	for (int i = 0; i < tick->count; ++i)
	{
		const Drawing *drawing = &tick->drawings[i];
		if (drawing->owner == 0)
			continue;

		unsigned int slot = match_slot(drawing->owner, drawing->ordinal);
		while (tick->match[slot] != 0)
			slot = (slot + 1) & (MATCH_SLOTS - 1);
		tick->match[slot] = i + 1;
	}
}

// Rounds a position to a pixel. Drawings at the same distance from each other
// before rounding stay that far apart, so an enemy on the ground stays in step
// with the ground.
static int whole_pixel(float position)
{
	return (int)floorf(position + 0.5f);
}

static float lead_x, lead_y;

void interp_lead(float x, float y)
{
	lead_x = x;
	lead_y = y;
}

static void draw(const Drawing *drawing, int x, int y, SDL_Surface *surface)
{
	const Sprite2_array sprite2s = { .data = (Uint8 *)drawing->data, .size = drawing->a };

	switch ((InterpOp)drawing->op)
	{
	case INTERP_OP_CLEAR:
		SDL_FillRect(surface, NULL, 0);
		break;
	case INTERP_OP_FILL_RECT:
		fill_rectangle_xy(surface, x, y, drawing->a, drawing->b, drawing->c);
		break;
	case INTERP_OP_FILTER_SCREEN:
		filter_screen(surface, drawing->a, drawing->b);
		break;
	case INTERP_OP_STAR:
		draw_star(surface, x, y, drawing->a);
		break;
	case INTERP_OP_BG_ROW:
		blit_background_row(surface, x, y, (Uint8 **)drawing->data);
		break;
	case INTERP_OP_BG_ROW_BLEND:
		blit_background_row_blend(surface, x, y, (Uint8 **)drawing->data);
		break;
	case INTERP_OP_SPRITE:
		blit_sprite(surface, x, y, drawing->a, drawing->b);
		break;
	case INTERP_OP_SPRITE_BLEND:
		blit_sprite_blend(surface, x, y, drawing->a, drawing->b);
		break;
	case INTERP_OP_SPRITE_HV_UNSAFE:
		blit_sprite_hv_unsafe(surface, x, y, drawing->a, drawing->b, drawing->c >> 8, (Sint8)drawing->c);
		break;
	case INTERP_OP_SPRITE_HV:
		blit_sprite_hv(surface, x, y, drawing->a, drawing->b, drawing->c >> 8, (Sint8)drawing->c);
		break;
	case INTERP_OP_SPRITE_HV_BLEND:
		blit_sprite_hv_blend(surface, x, y, drawing->a, drawing->b, drawing->c >> 8, (Sint8)drawing->c);
		break;
	case INTERP_OP_SPRITE_DARK:
		blit_sprite_dark(surface, x, y, drawing->a, drawing->b, drawing->c);
		break;
	case INTERP_OP_SPRITE2:
		blit_sprite2(surface, x, y, sprite2s, drawing->b);
		break;
	case INTERP_OP_SPRITE2_CLIP:
		blit_sprite2_clip(surface, x, y, sprite2s, drawing->b);
		break;
	case INTERP_OP_SPRITE2_BLEND:
		blit_sprite2_blend(surface, x, y, sprite2s, drawing->b);
		break;
	case INTERP_OP_SPRITE2_DARKEN:
		blit_sprite2_darken(surface, x, y, sprite2s, drawing->b);
		break;
	case INTERP_OP_SPRITE2_FILTER:
		blit_sprite2_filter(surface, x, y, sprite2s, drawing->b, drawing->c);
		break;
	case INTERP_OP_SPRITE2_FILTER_CLIP:
		blit_sprite2_filter_clip(surface, x, y, sprite2s, drawing->b, drawing->c);
		break;
	case INTERP_OP_MASK_OUTLINE:
		blit_mask_outline(surface, x, y, drawing->data, drawing->c);
		break;
	case INTERP_OP_POWER_GAUGE:
		draw_power_gauge(surface, x, y, drawing->a);
		break;
	case INTERP_OP_PIXELS:
		// Runs of pixels: offset, length, then the pixels.
		for (const Uint8 *run = drawing->data, *end = run + drawing->a; run < end; )
		{
			Uint32 offset;
			Uint16 length;
			memcpy(&offset, run, sizeof(offset));
			memcpy(&length, run + sizeof(offset), sizeof(length));
			run += sizeof(offset) + sizeof(length);

			memcpy((Uint8 *)surface->pixels + offset, run, length);
			run += length;
		}
		break;
	}
}

static int ceil_div(int a, int b)
{
	return a >= 0 ? (a + b - 1) / b : -(-a / b);
}

// Returns the number of rows in a Sprite2. Every Sprite2 is 12 pixels wide.
static int sprite2_height(const Uint8 *sprite2s, unsigned int index)
{
	Uint16 offset;
	memcpy(&offset, sprite2s + (index - 1) * sizeof(offset), sizeof(offset));

	int rows = 1;
	for (const Uint8 *data = sprite2s + SDL_SwapLE16(offset); *data != 0x0f; ++data)
	{
		const unsigned int count = *data >> 4;
		if (count == 0)
			++rows;
		data += count;
	}
	return rows;
}

// Returns the rectangle of pixels that a drawing can change when it's drawn at
// (x, y), clipped to the surface.
static SDL_Rect bounds(const Drawing *drawing, int x, int y)
{
	SDL_Rect rect = { 0, 0, vga_width, vga_height };

	switch ((InterpOp)drawing->op)
	{
	case INTERP_OP_FILL_RECT:
		rect = (SDL_Rect){ x, y, drawing->a - x + 1, drawing->b - y + 1 };
		break;
	case INTERP_OP_STAR:
		rect = (SDL_Rect){ x - 1, y - 1, 3, 3 };
		break;
	case INTERP_OP_BG_ROW:
	case INTERP_OP_BG_ROW_BLEND:
		rect = (SDL_Rect){ x, y, 12 * 24, 28 };
		break;
	case INTERP_OP_SPRITE:
	case INTERP_OP_SPRITE_BLEND:
	case INTERP_OP_SPRITE_HV_UNSAFE:
	case INTERP_OP_SPRITE_HV:
	case INTERP_OP_SPRITE_HV_BLEND:
	case INTERP_OP_SPRITE_DARK:
		rect = (SDL_Rect){ x, y, get_sprite_width(drawing->a, drawing->b), get_sprite_height(drawing->a, drawing->b) };
		break;
	case INTERP_OP_SPRITE2:
	case INTERP_OP_SPRITE2_CLIP:
	case INTERP_OP_SPRITE2_BLEND:
	case INTERP_OP_SPRITE2_DARKEN:
	case INTERP_OP_SPRITE2_FILTER:
	case INTERP_OP_SPRITE2_FILTER_CLIP:
		rect = (SDL_Rect){ x, y, 12, sprite2_height(drawing->data, drawing->b) };
		break;
	case INTERP_OP_MASK_OUTLINE:
		rect = (SDL_Rect){ x, y, OUTLINE_MASK_WIDTH, OUTLINE_MASK_HEIGHT };
		break;
	case INTERP_OP_POWER_GAUGE:
		rect = (SDL_Rect){ x, y, POWER_GAUGE_WIDTH, POWER_GAUGE_HEIGHT };
		break;
	case INTERP_OP_CLEAR:
	case INTERP_OP_FILTER_SCREEN:
	case INTERP_OP_PIXELS:
		break;
	}

	// Most drawing functions write to the surface as one run of memory, so a
	// drawing that crosses the left or right side continues on the row above
	// or below.
	if (rect.x < 0 || rect.x + rect.w > vga_width)
		rect = (SDL_Rect){ 0, rect.y - 1, vga_width, rect.h + 2 };

	const SDL_Rect surface = { 0, 0, vga_width, vga_height };
	if (!SDL_IntersectRect(&rect, &surface, &rect))
		rect.w = rect.h = 0;
	return rect;
}

// Sets a FINE x FINE block of a fine surface to `color`. The block's top left
// pixel is (fine_x, fine_y), and the block can cross the surface's top or left
// side.
static void fill_block(Uint8 *pixels, int fine_x, int fine_y, Uint8 color)
{
	const int left = MAX(fine_x, 0), top = MAX(fine_y, 0);

	for (int y = top; y < fine_y + FINE; ++y)
		memset(&pixels[y * FINE_WIDTH + left], color, fine_x + FINE - left);
}

// Draws on a fine surface, with the drawing's position given in fine pixels.
static void draw_fine(const Drawing *drawing, int fine_x, int fine_y, Uint8 *pixels)
{
	switch ((InterpOp)drawing->op)
	{
	case INTERP_OP_CLEAR:
		memset(pixels, 0, FINE_WIDTH * FINE_HEIGHT);
		return;
	case INTERP_OP_FILTER_SCREEN:
		filter_pixels(pixels + 24 * FINE, 264 * FINE, 184 * FINE, FINE_WIDTH, drawing->a, drawing->b);
		return;
	case INTERP_OP_PIXELS:
		for (const Uint8 *run = drawing->data, *end = run + drawing->a; run < end; )
		{
			Uint32 offset;
			Uint16 length;
			memcpy(&offset, run, sizeof(offset));
			memcpy(&length, run + sizeof(offset), sizeof(length));
			run += sizeof(offset) + sizeof(length);

			for (Uint32 i = offset; i < offset + length; ++i)
				fill_block(pixels, i % vga_width * FINE, i / vga_width * FINE, *run++);
		}
		return;
	default:
		break;
	}

	// The view pixel that the drawing is drawn at, and the drawing's offset
	// from that pixel in fine pixels. x and y are rounded up, so the offset is
	// zero or negative and the view always samples the surface's top row and
	// left column. The playfield starts at the top row. The view can miss the
	// last FINE - 1 rows and columns at the bottom and right, which the screen
	// doesn't show.
	const int x = ceil_div(fine_x, FINE), y = ceil_div(fine_y, FINE);
	const int offset_x = fine_x - x * FINE, offset_y = fine_y - y * FINE;

	const SDL_Rect rect = bounds(drawing, x, y);
	if (rect.w == 0)
		return;

	Uint8 *const view_pixels = view->pixels;
	for (int row = rect.y; row < rect.y + rect.h; ++row)
	{
		const Uint8 *in = &pixels[MAX(row * FINE + offset_y, 0) * FINE_WIDTH];
		Uint8 *out = &view_pixels[row * vga_width + rect.x];
		for (int i = 0; i < rect.w; ++i)
			out[i] = in[MAX((rect.x + i) * FINE + offset_x, 0)];
		memcpy(&view_before[row * vga_width + rect.x], out, rect.w);
	}

	draw(drawing, x, y, view);

	// Write each view pixel that the drawing changed to the fine surface as a
	// FINE x FINE block. Leave the rest of the fine surface as earlier
	// drawings, at other offsets, drew it. A view pixel that the drawing set
	// to the colour it already had counts as unchanged.
	for (int row = rect.y; row < rect.y + rect.h; ++row)
	{
		const Uint8 *now = &view_pixels[row * vga_width + rect.x], *before = &view_before[row * vga_width + rect.x];
		if (memcmp(now, before, rect.w) == 0)
			continue;

		for (int i = 0; i < rect.w; ++i)
			if (now[i] != before[i])
				fill_block(pixels, (rect.x + i) * FINE + offset_x, row * FINE + offset_y, now[i]);
	}
}

// Replays drawings [from, to) of a tick. Without `before`, each drawing goes
// exactly where the game drew it. With it, each goes where it really belongs,
// fraction of a pixel included, and one that has a match in `before` is moved
// `back` of the way to where the match belonged. Without `surfaces`, replay
// draws on the fine surfaces and places each drawing to the nearest 1/FINE of
// a pixel.
static void replay(const Tick *tick, int from, int to, const Tick *before, float back, SDL_Surface *const surfaces[SURFACE_COUNT])
{
	// How far the first player's ship was last moved back.
	float ship_back_x = 0, ship_back_y = 0;

	for (int i = from; i < to; ++i)
	{
		const Drawing *drawing = &tick->drawings[i];
		int x = drawing->x, y = drawing->y;

		if (before == NULL)
		{
			if (surfaces != NULL)
				draw(drawing, x, y, surfaces[drawing->surface]);
			else
				draw_fine(drawing, x * FINE, y * FINE, fine[drawing->surface]);
			continue;
		}

		float exact_x = x + drawing->fraction;
		float back_y = 0;
		bool moved_back = false;

		// The first player's ship and what's drawn with it.
		const bool led = drawing->owner == (Uint32)INTERP_PLAYER << 16;

		const Drawing *match = drawing->owner != 0 ? find_match(before, drawing) : NULL;
		if (match != NULL)
		{
			float moved_x = exact_x - (match->x + match->fraction);
			float moved_y = y - match->y;

			if ((drawing->op == INTERP_OP_BG_ROW || drawing->op == INTERP_OP_BG_ROW_BLEND) &&
			    (match->op == INTERP_OP_BG_ROW || match->op == INTERP_OP_BG_ROW_BLEND))
			{
				// A background row starts at a different map tile once the
				// layer has scrolled past a whole tile. Tiles are 24x28.
				const int map_width = drawing->owner >> 16 == INTERP_BG3 ? 15 : 14;
				const int tiles = (Uint8 **)drawing->data - (Uint8 **)match->data;
				const int rows = (int)floorf((tiles + map_width / 2) / (float)map_width);
				const int columns = tiles - rows * map_width;

				moved_x -= columns * 24;
				moved_y -= rows * 28;
			}

			if (fabsf(moved_x) <= (float)MAX_SHIFT && fabsf(moved_y) <= (float)MAX_SHIFT)
			{
				exact_x -= moved_x * back;
				back_y = moved_y * back;
				moved_back = true;

				if (led)
				{
					ship_back_x = moved_x * back;
					ship_back_y = back_y;
				}
			}
		}

		if (led)
		{
			// A drawing that's drawn with the ship but has no match, such as
			// a sidekick on its first tick, is moved back as far as the ship
			// was.
			if (!moved_back)
			{
				exact_x -= ship_back_x;
				back_y = ship_back_y;
			}

			exact_x += lead_x;
			back_y -= lead_y;
		}

		if (surfaces != NULL)
			draw(drawing, whole_pixel(exact_x), y - whole_pixel(back_y), surfaces[drawing->surface]);
		else
			draw_fine(drawing, whole_pixel(exact_x * (float)FINE), y * FINE - whole_pixel(back_y * (float)FINE), fine[drawing->surface]);
	}
}

// Appends the pixels of a surface that differ from its shadow as a drawing,
// then makes the shadow equal the surface.
static void record_differences(int surface)
{
	const Uint8 *real = real_surface(surface)->pixels;
	Uint8 *expected = shadow[surface]->pixels;

	if (memcmp(real, expected, SURFACE_BYTES) == 0)
		return;

	Uint8 *const runs = &cur->pixel_runs[cur->pixel_run_bytes];
	Uint8 *out = runs, *const out_end = &cur->pixel_runs[PIXEL_RUN_BYTES];

	for (Uint32 i = 0; i < SURFACE_BYTES; )
	{
		if (real[i] == expected[i])
		{
			++i;
			continue;
		}

		Uint32 offset = i;
		while (i < SURFACE_BYTES && real[i] != expected[i])
			++i;
		Uint16 length = i - offset;

		if (cur->count == MAX_DRAWINGS || (size_t)(out_end - out) < sizeof(offset) + sizeof(length) + length)
		{
			cur->truncated = true;
			break;
		}

		memcpy(out, &offset, sizeof(offset));
		memcpy(out + sizeof(offset), &length, sizeof(length));
		memcpy(out + sizeof(offset) + sizeof(length), &real[offset], length);
		out += sizeof(offset) + sizeof(length) + length;
	}

	memcpy(expected, real, SURFACE_BYTES);

	if (cur->truncated)
		return;

	cur->pixel_run_bytes += out - runs;
	cur->drawings[cur->count++] = (Drawing){ .op = INTERP_OP_PIXELS, .surface = surface, .data = runs, .a = out - runs };
}

// Replays the latest tick onto the scratch surfaces and returns the one that
// holds the playfield, or NULL if the tick can't be replayed.
static SDL_Surface *render(const Tick *before, float back)
{
	if (!cur->complete || cur->truncated)
		return NULL;

	for (int i = 0; i < SURFACE_COUNT; ++i)
		memcpy(scratch[i]->pixels, cur->start[i], SURFACE_BYTES);

	replay(cur, 0, cur->count, before, back, scratch);

	return scratch[0];
}

// Replays the latest tick onto the fine surfaces and returns the pixels of the
// surface that holds the playfield, or NULL if the tick can't be replayed.
static const Uint8 *render_fine(const Tick *before, float back)
{
	if (!cur->complete || cur->truncated)
		return NULL;

	// Most levels draw on the first surface only.
	bool used[SURFACE_COUNT] = { true };
	for (int i = 0; i < cur->count; ++i)
		used[cur->drawings[i].surface] = true;

	for (int i = 0; i < SURFACE_COUNT; ++i)
	{
		if (!used[i])
			continue;

		for (int y = 0; y < vga_height; ++y)
		{
			Uint8 *const row = &fine[i][y * FINE * FINE_WIDTH];
			for (int x = 0; x < vga_width; ++x)
				memset(&row[x * FINE], cur->start[i][y * vga_width + x], FINE);
			for (int copy = 1; copy < FINE; ++copy)
				memcpy(&row[copy * FINE_WIDTH], row, FINE_WIDTH);
		}
	}

	replay(cur, 0, cur->count, before, back, NULL);

	return fine[0];
}

static void start_recording(void)
{
	create_surfaces();

	cur->complete = false;
	cur->truncated = false;
	cur->count = 0;
	cur->pixel_run_bytes = 0;

	for (int i = 0; i < SURFACE_COUNT; ++i)
	{
		memcpy(cur->start[i], real_surface(i)->pixels, SURFACE_BYTES);
		memcpy(shadow[i]->pixels, real_surface(i)->pixels, SURFACE_BYTES);
	}

	synced = 0;
	owner = 0;
	fraction = 0;
	interp_recording = true;
}

void interp_reset(void)
{
	prev->complete = false;
	cur->complete = false;

	// The drawings so far are already on the game's surfaces, so recording
	// can start over from here.
	if (interp_recording)
		start_recording();
}

void interp_begin_tick(void)
{
	if (cur->complete)
	{
		Tick *const completed = cur;
		cur = prev;
		prev = completed;
	}

	start_recording();
}

void interp_end_tick(void)
{
	if (!interp_recording)
		return;

	interp_sync();
	interp_recording = false;

	build_matches(cur);
	cur->complete = true;

	// Self-check: a replay of the whole tick must equal the picture the game
	// drew. Also reports how much of the picture came from code that doesn't
	// record its drawing, which is the part that can't move between ticks.
	static int check = -1;
	if (check == -1)
		check = SDL_getenv("TYRIAN_INTERP_CHECK") != NULL;
	if (check)
	{
		static unsigned int tick_count, differing, fine_differing, unrecorded_bytes, unrecorded_max;

		const SDL_Surface *replayed = render(NULL, 0);
		const Uint8 *real = game_screen->pixels, *again = replayed != NULL ? replayed->pixels : real;
		for (int i = 0; i < SURFACE_BYTES; ++i)
			differing += real[i] != again[i];

		// A replay onto the fine surfaces with every drawing on a whole pixel
		// must equal the game's picture, enlarged FINE times.
		const Uint8 *fine_again = render_fine(NULL, 0);
		if (fine_again != NULL)
			for (int y = 0; y < FINE_HEIGHT; ++y)
				for (int x = 0; x < FINE_WIDTH; ++x)
					fine_differing += fine_again[y * FINE_WIDTH + x] != real[y / FINE * vga_width + x / FINE];

		unrecorded_bytes += cur->pixel_run_bytes;
		unrecorded_max = MAX(unrecorded_max, (unsigned int)cur->pixel_run_bytes);

		if (++tick_count % 350 == 0)
		{
			static Uint32 last_time;
			static unsigned int last_rendered;
			const Uint32 now = SDL_GetTicks();

			fprintf(stderr, "interp: %u ticks, %u pixels differ from a replay, %u from a fine replay, %u bytes a tick of unrecorded pixels (most %u), %d drawings, truncated %d, %.1f ticks/s, %.1f frames/s\n",
			        tick_count, differing, fine_differing, unrecorded_bytes / 350, unrecorded_max, cur->count, cur->truncated,
			        350000.0 / (now - last_time), (rendered - last_rendered) * 1000.0 / (now - last_time));
			differing = fine_differing = unrecorded_bytes = unrecorded_max = 0;
			last_time = now;
			last_rendered = rendered;
		}
	}
}

void interp_owner(InterpOwner new_owner, unsigned int index)
{
	owner = new_owner << 16 | (index & 0xffff);
	ordinal = 0;
}

void interp_owner_at(InterpOwner new_owner, unsigned int index, Uint16 new_ordinal)
{
	interp_owner(new_owner, index);
	ordinal = new_ordinal;
}

static Uint32 paused_owner;
static Uint16 paused_ordinal;

void interp_owner_pause(void)
{
	paused_owner = owner;
	paused_ordinal = ordinal;

	owner = 0;
	ordinal = 0;
}

void interp_owner_resume(void)
{
	owner = paused_owner;
	ordinal = paused_ordinal;
}

void interp_fraction(float new_fraction)
{
	fraction = new_fraction;
}

void interp_sync(void)
{
	if (!interp_recording)
		return;

	replay(cur, synced, cur->count, NULL, 0, shadow);

	for (int i = 0; i < SURFACE_COUNT; ++i)
		record_differences(i);

	synced = cur->count;
}

void interp_record_slow(InterpOp op, SDL_Surface *surface, int x, int y, const void *data, int a, int b, int c)
{
	const int index = surface == game_screen ? 0 : surface == VGAScreen2 ? 1 : -1;

	// A drawing that doesn't fit is picked up by interp_sync as pixels.
	if (index < 0 || cur->count == MAX_DRAWINGS)
		return;

	cur->drawings[cur->count++] = (Drawing){
		.op = op, .surface = index,
		.owner = owner, .ordinal = owner != 0 ? ordinal++ : 0,
		.x = x, .y = y, .fraction = fraction, .data = data, .a = a, .b = b, .c = c,
	};
}

SDL_Surface *interp_render(float alpha)
{
	++rendered;

	return render(prev->complete ? prev : NULL, 1 - SDL_clamp(alpha, 0, 1));
}

const Uint8 *interp_render_fine(float alpha)
{
	++rendered;

	return render_fine(prev->complete ? prev : NULL, 1 - SDL_clamp(alpha, 0, 1));
}
