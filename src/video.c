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
#include "video.h"

#include "interp.h"
#include "keyboard.h"
#include "opentyr.h"
#include "palette.h"
#include "video_scale.h"

#ifdef __IPHONEOS__
#include "ios.h"
#endif

#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *const scaling_mode_names[ScalingMode_MAX] = {
	"Center",
	"Integer",
	"Fit 8:5",
	"Fit 4:3",
};

int fullscreen_display;
#if defined(__TVOS__)
// With square pixels the picture is 8:5 and fills 90% of a 16:9 TV's width.
// At 4:3 it fills 75%.
ScalingMode scaling_mode = SCALE_ASPECT_8_5;
#elif defined(__IPHONEOS__)
// Fill the screen at the aspect ratio of the monitors the game was drawn for.
ScalingMode scaling_mode = SCALE_ASPECT_4_3;
#else
ScalingMode scaling_mode = SCALE_INTEGER;
#endif
// How the last frame was laid out, for the mouse functions. The whole screen
// is one piece unless the platform shows it in parts.
static VideoPiece pieces[VIDEO_MAX_PIECES] = { { { 0, 0, vga_width, vga_height }, { 0, 0, vga_width, vga_height } } };
static int piece_count = 1;

SDL_Surface *VGAScreen, *VGAScreenSeg;
SDL_Surface *VGAScreen2;
SDL_Surface *game_screen;

SDL_Window *main_window = NULL;
static SDL_Renderer *main_window_renderer = NULL;
SDL_PixelFormat *main_window_tex_format = NULL;
static SDL_Texture *main_window_texture = NULL;
static SDL_Texture *fine_texture = NULL;  // see video_show_fine
#ifdef __IPHONEOS__
static SDL_Texture *enlarged_texture = NULL;  // see enlarge_texture
#endif

static ScalerFunction scaler_function;

static void init_renderer(void);
static void deinit_renderer(void);
static void init_texture(void);
static void deinit_texture(void);

static int window_get_display_index(void);
static void window_center_in_display(int display_index);
static void calc_dst_render_rect(SDL_Surface *src_surface, SDL_Rect *dst_rect);
static void scale_and_flip(SDL_Surface *);

void init_video(void)
{
	if (SDL_WasInit(SDL_INIT_VIDEO))
		return;

	if (SDL_InitSubSystem(SDL_INIT_VIDEO) == -1)
	{
		fprintf(stderr, "error: failed to initialize SDL video: %s\n", SDL_GetError());
		exit(1);
	}

	// Create the software surfaces that the game renders to. These are all 320x200x8 regardless
	// of the window size or monitor resolution.
	VGAScreen = VGAScreenSeg = SDL_CreateRGBSurface(0, vga_width, vga_height, 8, 0, 0, 0, 0);
	VGAScreen2 = SDL_CreateRGBSurface(0, vga_width, vga_height, 8, 0, 0, 0, 0);
	game_screen = SDL_CreateRGBSurface(0, vga_width, vga_height, 8, 0, 0, 0, 0);

	// The game code writes to surface->pixels directly without locking, so make sure that we
	// indeed created software surfaces that support this.
	assert(!SDL_MUSTLOCK(VGAScreen));
	assert(!SDL_MUSTLOCK(VGAScreen2));
	assert(!SDL_MUSTLOCK(game_screen));

	JE_clr256(VGAScreen);

	// Create the window with a temporary initial size, hidden until we set up the
	// scaler and find the true window size
	main_window = SDL_CreateWindow(opentyrian_str,
		SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
		vga_width, vga_height, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN
#ifdef __IPHONEOS__
		// Render at the screen's pixel size, not its smaller point size.
		| SDL_WINDOW_ALLOW_HIGHDPI
#endif
		);

	if (main_window == NULL)
	{
		fprintf(stderr, "error: failed to create window: %s\n", SDL_GetError());
		exit(EXIT_FAILURE);
	}

#ifdef __IPHONEOS__
	ios_init_window(main_window);
#endif

	reinit_fullscreen(fullscreen_display);
	init_renderer();
	init_texture();
	init_scaler(scaler);

	SDL_ShowWindow(main_window);

	SDL_SetRenderDrawColor(main_window_renderer, 0, 0, 0, 255);
	SDL_RenderClear(main_window_renderer);
	SDL_RenderPresent(main_window_renderer);
}

void deinit_video(void)
{
	deinit_texture();
	deinit_renderer();

	SDL_DestroyWindow(main_window);

	SDL_FreeSurface(VGAScreenSeg);
	SDL_FreeSurface(VGAScreen2);
	SDL_FreeSurface(game_screen);

	SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

static void init_renderer(void)
{
	main_window_renderer = SDL_CreateRenderer(main_window, -1, 0);

	if (main_window_renderer == NULL)
	{
		fprintf(stderr, "error: failed to create renderer: %s\n", SDL_GetError());
		exit(EXIT_FAILURE);
	}
}

static void deinit_renderer(void)
{
	if (main_window_renderer != NULL)
	{
		SDL_DestroyRenderer(main_window_renderer);
		main_window_renderer = NULL;
	}
}

static void init_texture(void)
{
	assert(main_window_renderer != NULL);

	int bpp = 32; // TODOSDL2
	Uint32 format = bpp == 32 ? SDL_PIXELFORMAT_RGB888 : SDL_PIXELFORMAT_RGB565;
	int scaler_w = scalers[scaler].width;
	int scaler_h = scalers[scaler].height;

	main_window_tex_format = SDL_AllocFormat(format);

	main_window_texture = SDL_CreateTexture(main_window_renderer, format, SDL_TEXTUREACCESS_STREAMING, scaler_w, scaler_h);

	if (main_window_texture == NULL)
	{
		fprintf(stderr, "error: failed to create scaler texture %dx%dx%s: %s\n", scaler_w, scaler_h, SDL_GetPixelFormatName(format), SDL_GetError());
		exit(EXIT_FAILURE);
	}
}

static void deinit_texture(void)
{
#ifdef __IPHONEOS__
	if (enlarged_texture != NULL)
	{
		SDL_DestroyTexture(enlarged_texture);
		enlarged_texture = NULL;
	}
#endif

	if (main_window_texture != NULL)
	{
		SDL_DestroyTexture(main_window_texture);
		main_window_texture = NULL;
	}

	if (fine_texture != NULL)
	{
		SDL_DestroyTexture(fine_texture);
		fine_texture = NULL;
	}

	if (main_window_tex_format != NULL)
	{
		SDL_FreeFormat(main_window_tex_format);
		main_window_tex_format = NULL;
	}
}

static int window_get_display_index(void)
{
	return SDL_GetWindowDisplayIndex(main_window);
}

static void window_center_in_display(int display_index)
{
	int win_w, win_h;
	SDL_GetWindowSize(main_window, &win_w, &win_h);

	SDL_Rect bounds;
	SDL_GetDisplayBounds(display_index, &bounds);

	SDL_SetWindowPosition(main_window, bounds.x + (bounds.w - win_w) / 2, bounds.y + (bounds.h - win_h) / 2);
}

void reinit_fullscreen(int new_display)
{
	fullscreen_display = new_display;

	if (fullscreen_display >= SDL_GetNumVideoDisplays())
	{
		fullscreen_display = 0;
	}

	SDL_SetWindowFullscreen(main_window, SDL_FALSE);
	SDL_SetWindowSize(main_window, scalers[scaler].width, scalers[scaler].height);

	if (fullscreen_display == -1)
	{
		window_center_in_display(window_get_display_index());
	}
	else
	{
		window_center_in_display(fullscreen_display);

		if (SDL_SetWindowFullscreen(main_window, SDL_WINDOW_FULLSCREEN_DESKTOP) != 0)
		{
			reinit_fullscreen(-1);
			return;
		}
	}
}

void video_on_win_resize(void)
{
	int w, h;
	int scaler_w, scaler_h;

	// Tell video to reinit if the window was manually resized by the user.
	// Also enforce a minimum size on the window.

	SDL_GetWindowSize(main_window, &w, &h);
	scaler_w = scalers[scaler].width;
	scaler_h = scalers[scaler].height;

	if (w < scaler_w || h < scaler_h)
	{
		w = w < scaler_w ? scaler_w : w;
		h = h < scaler_h ? scaler_h : h;

		SDL_SetWindowSize(main_window, w, h);
	}
}

void toggle_fullscreen(void)
{
	if (fullscreen_display != -1)
		reinit_fullscreen(-1);
	else
		reinit_fullscreen(SDL_GetWindowDisplayIndex(main_window));
}

bool init_scaler(unsigned int new_scaler)
{
	int w = scalers[new_scaler].width,
	    h = scalers[new_scaler].height;
	int bpp = main_window_tex_format->BitsPerPixel; // TODOSDL2

	scaler = new_scaler;

	deinit_texture();
	init_texture();

	if (fullscreen_display == -1)
	{
		// Changing scalers, when not in fullscreen mode, forces the window
		// to resize to exactly match the scaler's output dimensions.
		SDL_SetWindowSize(main_window, w, h);
		window_center_in_display(window_get_display_index());
	}

	switch (bpp)
	{
	case 32:
		scaler_function = scalers[scaler].scaler32;
		break;
	case 16:
		scaler_function = scalers[scaler].scaler16;
		break;
	default:
		scaler_function = NULL;
		break;
	}

	if (scaler_function == NULL)
	{
		assert(false);
		return false;
	}

	return true;
}

bool set_scaling_mode_by_name(const char *name)
{
	for (int i = 0; i < ScalingMode_MAX; ++i)
	{
		 if (strcmp(name, scaling_mode_names[i]) == 0)
		 {
			 scaling_mode = i;
			 return true;
		 }
	}
	return false;
}

void JE_clr256(SDL_Surface *screen)
{
	interp_record(INTERP_OP_CLEAR, screen, 0, 0, NULL, 0, 0, 0);

	SDL_FillRect(screen, NULL, 0);
}

void JE_showVGA(void) 
{ 
	scale_and_flip(VGAScreen); 
}

bool video_wait_frame(double *time)
{
#ifdef __IPHONEOS__
	return ios_wait_frame(time);
#else
	(void)time;
	return false;
#endif
}

static void calc_dst_render_rect(SDL_Surface *const src_surface, SDL_Rect *const dst_rect)
{
	// Decides how the logical output texture (after software scaling applied) will fit
	// in the window.

	// The renderer's size is the window's size unless the window is high-DPI.
	int win_w, win_h;
	SDL_GetRendererOutputSize(main_window_renderer, &win_w, &win_h);

	int maxh_width, maxw_height;

	switch (scaling_mode)
	{
	case SCALE_CENTER:
		SDL_QueryTexture(main_window_texture, NULL, NULL, &dst_rect->w, &dst_rect->h);
		break;
	case SCALE_INTEGER:
		dst_rect->w = src_surface->w;
		dst_rect->h = src_surface->h;
		while (dst_rect->w + src_surface->w <= win_w && dst_rect->h + src_surface->h <= win_h)
		{
			dst_rect->w += src_surface->w;
			dst_rect->h += src_surface->h;
		}
		break;
	case SCALE_ASPECT_8_5:
		maxh_width = win_h * (8.f / 5.f);
		maxw_height = win_w * (5.f / 8.f);

		if (maxh_width > win_w)
		{
			dst_rect->w = win_w;
			dst_rect->h = maxw_height;
		}
		else
		{
			dst_rect->w = maxh_width;
			dst_rect->h = win_h;
		}
		break;
	case SCALE_ASPECT_4_3:
		maxh_width = win_h * (4.f / 3.f);
		maxw_height = win_w * (3.f / 4.f);

		if (maxh_width > win_w)
		{
			dst_rect->w = win_w;
			dst_rect->h = maxw_height;
		}
		else
		{
			dst_rect->w = maxh_width;
			dst_rect->h = win_h;
		}
		break;
	case ScalingMode_MAX:
		assert(false);
		break;
	}

	dst_rect->x = (win_w - dst_rect->w) / 2;
	dst_rect->y = (win_h - dst_rect->h) / 2;
}

#ifdef __IPHONEOS__
// Copies the output texture, without smoothing, to an enlarged texture that's
// `factor_x` times as wide and `factor_y` times as tall. Returns the enlarged
// texture, which the renderer then scales to the window with smoothing. A
// picture scaled straight to a window that isn't a whole multiple of its size
// has uneven pixels without smoothing and blurred pixels with smoothing. The
// factors differ at 4:3, where the game's pixels are taller than they are wide.
static SDL_Texture *enlarge_texture(SDL_Texture *texture, int factor_x, int factor_y)
{
	Uint32 format;
	int w, h, enlarged_w = 0, enlarged_h = 0;
	SDL_QueryTexture(texture, &format, NULL, &w, &h);
	if (enlarged_texture != NULL)
		SDL_QueryTexture(enlarged_texture, NULL, NULL, &enlarged_w, &enlarged_h);

	if (enlarged_w != w * factor_x || enlarged_h != h * factor_y)
	{
		if (enlarged_texture != NULL)
			SDL_DestroyTexture(enlarged_texture);

		enlarged_texture = SDL_CreateTexture(main_window_renderer, format, SDL_TEXTUREACCESS_TARGET, w * factor_x, h * factor_y);
		if (enlarged_texture == NULL)
		{
			fprintf(stderr, "warning: failed to create a %dx%d texture: %s\n", w * factor_x, h * factor_y, SDL_GetError());
			return texture;
		}
		SDL_SetTextureScaleMode(enlarged_texture, SDL_ScaleModeLinear);
	}

	SDL_SetRenderTarget(main_window_renderer, enlarged_texture);
	SDL_RenderCopy(main_window_renderer, texture, NULL, NULL);
	SDL_SetRenderTarget(main_window_renderer, NULL);

	return enlarged_texture;
}
#endif

// Shows a texture of any size that holds the picture of `src_surface`.
static void present(SDL_Texture *texture, SDL_Surface *src_surface)
{
	// Decide where the picture goes, and save that for the mouse functions.
	pieces[0].src = (SDL_Rect){ 0, 0, src_surface->w, src_surface->h };
	calc_dst_render_rect(src_surface, &pieces[0].dst);
	piece_count = 1;

	int texture_w, texture_h;
	SDL_QueryTexture(texture, NULL, NULL, &texture_w, &texture_h);

#ifdef __IPHONEOS__
	ios_match_screen_scale(main_window);

	int win_w, win_h;
	SDL_GetRendererOutputSize(main_window_renderer, &win_w, &win_h);
	piece_count = ios_layout(pieces, win_w, win_h);

	float largest_x = 1, largest_y = 1;
	for (int i = 0; i < piece_count; ++i)
	{
		largest_x = MAX(largest_x, (float)pieces[i].dst.w * src_surface->w / (pieces[i].src.w * texture_w));
		largest_y = MAX(largest_y, (float)pieces[i].dst.h * src_surface->h / (pieces[i].src.h * texture_h));
	}
	texture = enlarge_texture(texture, (int)ceilf(largest_x), (int)ceilf(largest_y));
#endif

	// Clear the window and blit the output texture to it
	SDL_SetRenderDrawColor(main_window_renderer, 0, 0, 0, 255);
	SDL_RenderClear(main_window_renderer);
	SDL_QueryTexture(texture, NULL, NULL, &texture_w, &texture_h);
	for (int i = 0; i < piece_count; ++i)
	{
		// The piece in the texture's pixels.
		const SDL_Rect src = {
			pieces[i].src.x * texture_w / src_surface->w, pieces[i].src.y * texture_h / src_surface->h,
			pieces[i].src.w * texture_w / src_surface->w, pieces[i].src.h * texture_h / src_surface->h,
		};
		SDL_RenderCopy(main_window_renderer, texture, &src, &pieces[i].dst);
	}
#ifdef __IPHONEOS__
	ios_touch_draw(main_window_renderer);
#endif
	SDL_RenderPresent(main_window_renderer);
}

static void scale_and_flip(SDL_Surface *src_surface)
{
	assert(src_surface->format->BitsPerPixel == 8);

	// Do software scaling
	assert(scaler_function != NULL);
	scaler_function(src_surface, main_window_texture);

	present(main_window_texture, src_surface);
}

bool video_can_show_fine(void)
{
	// A scaler such as hq4x takes its input at the game's size.
	return scalers[scaler].width == vga_width && main_window_tex_format->BitsPerPixel == 32;
}

void video_show_fine(SDL_Surface *screen, const Uint8 *playfield, int playfield_pitch, int scale)
{
	enum { PLAYFIELD_WIDTH = 264, PLAYFIELD_HEIGHT = 184 };

	const int width = screen->w * scale, height = screen->h * scale;

	int texture_w = 0, texture_h = 0;
	if (fine_texture != NULL)
		SDL_QueryTexture(fine_texture, NULL, NULL, &texture_w, &texture_h);
	if (texture_w != width || texture_h != height)
	{
		if (fine_texture != NULL)
			SDL_DestroyTexture(fine_texture);

		fine_texture = SDL_CreateTexture(main_window_renderer, main_window_tex_format->format, SDL_TEXTUREACCESS_STREAMING, width, height);
		if (fine_texture == NULL)
		{
			fprintf(stderr, "error: failed to create a %dx%d texture: %s\n", width, height, SDL_GetError());
			exit(EXIT_FAILURE);
		}
	}

	void *locked;
	int pitch;
	SDL_LockTexture(fine_texture, NULL, &locked, &pitch);

	for (int y = 0; y < height; ++y)
	{
		Uint32 *out = (Uint32 *)((Uint8 *)locked + y * pitch);
		const Uint8 *const screen_row = (Uint8 *)screen->pixels + y / scale * screen->pitch;
		int x = 0;

		if (y / scale < PLAYFIELD_HEIGHT)
		{
			const Uint8 *const row = playfield + y * playfield_pitch;
			for (; x < PLAYFIELD_WIDTH * scale; ++x)
				*out++ = rgb_palette[row[x]];
		}
		else if (y % scale != 0)
		{
			// This row repeats the row above.
			memcpy(out, (Uint8 *)out - pitch, width * sizeof(*out));
			continue;
		}

		for (; x < width; ++x)
			*out++ = rgb_palette[screen_row[x / scale]];
	}

	SDL_UnlockTexture(fine_texture);

	present(fine_texture, screen);
}

// The piece that shows a point of the game's screen, or the first piece.
static const VideoPiece *piece_at_screen_point(int x, int y)
{
	const SDL_Point point = { x, y };
	for (int i = 0; i < piece_count; ++i)
		if (SDL_PointInRect(&point, &pieces[i].src))
			return &pieces[i];
	return &pieces[0];
}

// The piece shown at a point of the window, or the first piece.
static const VideoPiece *piece_at_window_point(int x, int y)
{
	const SDL_Point point = { x, y };
	for (int i = 0; i < piece_count; ++i)
		if (SDL_PointInRect(&point, &pieces[i].dst))
			return &pieces[i];
	return &pieces[0];
}

/** Maps a specified point in game screen coordinates to window coordinates. */
void mapScreenPointToWindow(Sint32 *const inout_x, Sint32 *const inout_y)
{
	const VideoPiece *piece = piece_at_screen_point(*inout_x, *inout_y);
	*inout_x = (2 * (*inout_x - piece->src.x) + 1) * piece->dst.w / (2 * piece->src.w) + piece->dst.x;
	*inout_y = (2 * (*inout_y - piece->src.y) + 1) * piece->dst.h / (2 * piece->src.h) + piece->dst.y;
}

/** Maps a specified point in window coordinates to game screen coordinates. */
void mapWindowPointToScreen(Sint32 *const inout_x, Sint32 *const inout_y)
{
	const VideoPiece *piece = piece_at_window_point(*inout_x, *inout_y);
	*inout_x = (2 * (*inout_x - piece->dst.x) + 1) * piece->src.w / (2 * piece->dst.w) + piece->src.x;
	*inout_y = (2 * (*inout_y - piece->dst.y) + 1) * piece->src.h / (2 * piece->dst.h) + piece->src.y;
}

/** Scales a distance in window coordinates to game screen coordinates. */
void scaleWindowDistanceToScreen(float *const inout_x, float *const inout_y)
{
	// The first piece holds the playfield, which is what a drag moves across.
	*inout_x = *inout_x * pieces[0].src.w / pieces[0].dst.w;
	*inout_y = *inout_y * pieces[0].src.h / pieces[0].dst.h;
}
