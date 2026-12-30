// Touch controls.
//
// The engine already plays with a mouse: relative motion moves the ship, the
// left button fires, and menus follow the pointer. So a finger that lands
// outside the on-screen buttons becomes that mouse. Dragging it moves the ship
// by the same distance, and the weapons fire while it's down. A finger on a
// button holds the key the button stands for.
//
// SDL can turn touches into mouse events itself, but it only follows the first
// finger and it reports the gap between two touches as motion, which would
// throw the ship across the screen. ios_init_window turns that off.

#include "ios.h"

#include "config.h"
#include "episodes.h"
#include "finger.h"
#include "fonthand.h"
#include "joystick.h"
#include "keyboard.h"
#include "nortsong.h"
#include "palette.h"
#include "pcxmast.h"
#include "player.h"
#include "sprite.h"
#include "stick.h"
#include "varz.h"
#include "video.h"

#include <QuartzCore/CABase.h>

#include <stdio.h>
#include <string.h>

enum
{
	BUTTON_MENU,
	BUTTON_SPECIAL,
	BUTTON_REAR_MODE,
	BUTTON_RIGHT_SIDEKICK,
	BUTTON_LEFT_SIDEKICK,
	BUTTON_FIRE,
	BUTTON_WEAPON,  // in a Destruct battle, switches to the next weapon
	BUTTON_COUNT,
};

static bool button_held[BUTTON_COUNT];

// A tap on the fire button turns the main weapons off or on. While they're
// off, the steering finger moves the ship without firing, so the generator's
// power goes to the shield.
static bool fire_on = true;

// With the Steering setting at Stick, a level's buttons form a cluster. The
// fire button is in one corner, and the other buttons are in a band along two
// of its sides. `cluster_button` maps each segment of the band to a button.
static StickCluster cluster;
static int cluster_button[4];

// With the Steering setting at Stick, the steering finger is a stick. The
// stick's center is where the finger came down, and the knob is where the
// latest tick read the finger. Both are in renderer pixels.
static float stick_x, stick_y, knob_x, knob_y;
static float pixels_per_point = 1;

// The stick's radius in points, and the ship's speed in game pixels a tick
// with the finger at that radius. draw_stick draws the stick's ring and knob
// as polygons with STICK_DISC_CORNERS corners each.
static const float STICK_RADIUS = 40;
enum { STICK_MAX_SPEED = 5, STICK_DISC_CORNERS = 40 };

static SDL_FingerID button_finger[BUTTON_COUNT];

// The state of a battle in the Destruct minigame.
static bool battle;
static const char *weapon_name = "";
static unsigned int weapon_sprite;
static bool weapon_ready;

// The finger on the battlefield. A touch is a tap until the finger moves
// SWIPE_SLOP points, and then it becomes a drag. The drag's distance starts at
// zero there, so the crosshair doesn't jump when a drag begins. A finger that
// stays still for SWIPE_HOLD_MS is resting.
static const float SWIPE_SLOP = 6;
enum { SWIPE_HOLD_MS = 150 };
static bool swipe_down, swipe_drags;
static SDL_FingerID swipe_finger;
static float swipe_x, swipe_y;  // in renderer pixels
static Uint32 swipe_down_at;
static IosSwipe swipe_news;  // what the finger did since the last ios_touch_take_swipe call

static bool dragging;
static SDL_FingerID drag_finger;
static float drag_x, drag_y;  // the position the ship has followed to, in renderer pixels

// How far the finger has dragged that the ship hasn't moved yet, in game pixels.
static float pending_x, pending_y;

// ios_touch_take_drag saves these on each tick for the pictures shown until
// the next tick:
// - `taken`: how far the tick moved the ship.
// - `room_min`, `room_max`: how much farther the ship can go in each direction.
// - `taken_at`: when the tick took the drag, in SDL_GetTicks milliseconds.
// - `drag_takes`: how many ticks have taken the drag.
static SDL_Point taken, room_min, room_max;
static Uint32 taken_at;
static unsigned int drag_takes;

// A tick took the drag no longer ago than this while a level is running,
// at any game speed.
enum { TAKEN_RECENTLY_MS = 150 };

// The farthest a drag moves the ship in a tick. The mouse can move it this far.
enum { MAX_DRAG = 12 };

// Returns the key that a button presses. The game has no key that fires only
// the special weapon, so this function returns SDL_SCANCODE_UNKNOWN for the
// special button, and push_button_key skips it. A level reads that button once a
// tick with ios_touch_special_held instead. With the Steering setting at Drag,
// this function also returns SDL_SCANCODE_UNKNOWN for the fire button, which
// then turns the main weapons off or on. A level reads whether the weapons are
// on once a tick with ios_touch_fire_on. With the setting at Stick, the fire
// button presses the fire key.
static SDL_Scancode button_scancode(int button)
{
	switch (button)
	{
	case BUTTON_SPECIAL:        return SDL_SCANCODE_UNKNOWN;
	case BUTTON_FIRE:           return touchStick ? keySettings[KEY_SETTING_FIRE] : SDL_SCANCODE_UNKNOWN;
	case BUTTON_REAR_MODE:      return keySettings[KEY_SETTING_CHANGE_FIRE];
	case BUTTON_LEFT_SIDEKICK:  return keySettings[KEY_SETTING_LEFT_SIDEKICK];
	case BUTTON_RIGHT_SIDEKICK: return keySettings[KEY_SETTING_RIGHT_SIDEKICK];
	case BUTTON_WEAPON:         return SDL_SCANCODE_PAGEUP;  // the key that changes the right-hand player's weapon in Destruct
	default:                    return SDL_SCANCODE_ESCAPE;
	}
}

static SDL_FRect button_rects[BUTTON_COUNT];  // in renderer pixels

// Returns the items of the ship that has the rear weapon and the sidekicks.
// In a two-player level, the second ship has them.
static const PlayerItems *rear_items(void)
{
	return &player[twoPlayerMode ? 1 : 0].items;
}

// A super arcade ship has two special weapons, and the mode button swaps one
// for the other. Returns the weapon that the button would swap to. Returns 0
// when the ship isn't a super arcade ship, or when its two special weapons
// are the same.
static int swap_special(void)
{
	if (superArcadeMode == SA_NONE || superArcadeMode > SA_LASTSHIP)
		return 0;

	const int a = SASpecialWeapon[superArcadeMode - 1], b = SASpecialWeaponB[superArcadeMode - 1];
	return a == b ? 0 : player[0].items.special == a ? b : a;
}

// The menu button is always shown. The weapon button is shown only in a
// Destruct battle. Each of the others is shown only in a level, and only while
// pressing it does something.
static bool button_shown(int button)
{
#ifdef __TVOS__
	// Hides every touch button in the tvOS app, because a TV screen doesn't
	// sense touches.
	(void)button;
	return false;
#else
	// Hides the level's touch buttons while a game controller is
	// connected. The controller has a button for each action that the touch
	// buttons perform, so they would be duplicates that cover part of the
	// playfield.
	bool level_buttons = mouseRelativeEnabled;
	for (int j = 0; j < joysticks; ++j)
		level_buttons = level_buttons && joystick[j].handle == NULL;

	if (button == BUTTON_MENU)
		return true;
	if (button == BUTTON_WEAPON)
		return battle;
	if (!level_buttons)
		return false;

	switch (button)
	{
	case BUTTON_LEFT_SIDEKICK:
		return rear_items()->sidekick[LEFT_SIDEKICK] != 0;
	case BUTTON_RIGHT_SIDEKICK:
		return rear_items()->sidekick[RIGHT_SIDEKICK] != 0;
	case BUTTON_SPECIAL:
		// When the rear weapon has one mode, the mode button fires the
		// special weapon and this button would be a duplicate.
		return player[0].items.special > 0 && !modeButtonFiresSpecial();
	case BUTTON_REAR_MODE:
	{
		const int rear_modes = weaponPort[rear_items()->weapon[REAR_WEAPON].id].opnum;
		return modeButtonFiresSpecial() || swap_special() != 0 || rear_modes >= 2;
	}
	default:
		return true;
	}
#endif
}

static bool button_fires_special(int button)
{
	return button == BUTTON_SPECIAL || (button == BUTTON_REAR_MODE && modeButtonFiresSpecial());
}

// Returns true while a level's steering finger is a stick and the level's
// buttons are a cluster.
static bool stick_steers(void)
{
	return touchStick && button_shown(BUTTON_FIRE);
}

// Returns the number of the cluster segment that shows a button. Returns -1
// for the menu button and the fire button, and for every button while the
// level's buttons aren't a cluster.
static int cluster_segment(int button)
{
	for (int i = 0; stick_steers() && i < cluster.segments; ++i)
		if (cluster_button[i] == button)
			return i;
	return -1;
}

// Returns whether a touch at a position in renderer pixels presses a button.
static bool button_touched(int button, float x, float y)
{
	if (stick_steers() && button != BUTTON_MENU)
	{
		const int piece = stick_piece_at(&cluster, x, y, cluster.band / 4);
		return button == BUTTON_FIRE ? piece == STICK_PIECE_FIRE : piece >= 0 && cluster_button[piece] == button;
	}

	const SDL_FRect rect = button_rects[button];
	const float reach = rect.w / 8;  // fingers are less exact than the outline
	return x >= rect.x - reach && x < rect.x + rect.w + reach &&
	       y >= rect.y - reach && y < rect.y + rect.h + reach;
}

// Places the level's buttons as a cluster. `corner_x` and `corner_y` are the
// fire button's corner farthest from the band: its bottom right corner if
// `at_right` is true, and otherwise its bottom left corner. `size` is the
// length of an ordinary button's sides.
static void place_cluster(float corner_x, float corner_y, bool at_right, float size)
{
	const float fire = 1.3f * size, band = 0.72f * size;
	cluster = (StickCluster){ at_right ? corner_x - fire : corner_x, corner_y - fire, fire, band, !at_right, 0 };

	// The band's first segment is beside the fire button, and the last
	// segment is at the far end of the strip above the fire button. The left
	// sidekick's button is nearer the cluster's left side, and the right
	// sidekick's button is nearer its right side. `band_order` lists the
	// buttons from the first segment to the last. The band has a segment for
	// each listed button that is shown.
	const int band_order[4] = {
		at_right ? BUTTON_LEFT_SIDEKICK : BUTTON_RIGHT_SIDEKICK, BUTTON_SPECIAL,
		BUTTON_REAR_MODE, at_right ? BUTTON_RIGHT_SIDEKICK : BUTTON_LEFT_SIDEKICK,
	};
	for (int i = 0; i < 4; ++i)
		if (button_shown(band_order[i]))
			cluster_button[cluster.segments++] = band_order[i];

	// A segment's rectangle is where its icon and caption go.
	const float art = 0.9f * band;
	for (int i = 0; i < cluster.segments; ++i)
	{
		const StickPoint middle = stick_segment_middle(&cluster, i, art);
		button_rects[cluster_button[i]] = (SDL_FRect){ middle.x - art / 2, middle.y - art / 2, art, art };
	}
	button_rects[BUTTON_FIRE] = (SDL_FRect){ cluster.x, cluster.y, fire, fire };
}

// The playfield is the left 264 of the game screen's 320 columns.
enum { PLAYFIELD_W = 264 };

void ios_layout(const SDL_Rect *picture, int output_w, int output_h)
{
	float top, left, bottom, right;
	const float scale = ios_window_edges(main_window, &top, &left, &bottom, &right);
	const SDL_FRect safe = { left * scale, top * scale, output_w - (left + right) * scale, output_h - (top + bottom) * scale };

	// Collects every visible button except the menu button into `order`, from
	// the bottom of the column to the top.
	static const int column[] = { BUTTON_WEAPON, BUTTON_LEFT_SIDEKICK, BUTTON_RIGHT_SIDEKICK, BUTTON_REAR_MODE, BUTTON_SPECIAL, BUTTON_FIRE };
	int order[SDL_arraysize(column)], count = 0, shown = 0;
	for (size_t i = 0; i < SDL_arraysize(column); ++i)
	{
		if (button_shown(column[i]))
		{
			order[count++] = column[i];
			shown |= 1 << column[i];
		}
	}

	// The layout's inputs change rarely: on a rotation, on a fold, or with a
	// new weapon. Log a line for each change, so the log shows what the
	// system did and when.
	static float logged[8];
	const float inputs[8] = { output_w, output_h, top, left, bottom, right, mouseRelativeEnabled, shown };
	if (memcmp(logged, inputs, sizeof(logged)) != 0)
	{
		memcpy(logged, inputs, sizeof(logged));
		SDL_Log("layout at %u ms: %dx%d pixels, %g pixels a point, edges %g %g %g %g, in a level %d, buttons 0x%x",
		        (unsigned)SDL_GetTicks(), output_w, output_h, scale, top, left, bottom, right, mouseRelativeEnabled, shown);
	}

	const float size = 64 * scale, gap = 12 * scale;
	pixels_per_point = scale;

	// With the Steering setting at Stick, the cluster goes on the side
	// opposite the one that the buttons are on with Drag, because the thumb
	// that presses the buttons with Drag now holds the stick.
	const bool stick = stick_steers(), cluster_at_right = !touchButtonsRight;

	// A column at the left: the menu button at the top, the others stacked up
	// from the bottom. It's centered in the bar beside the picture when the
	// bar is wide enough, and otherwise sits at the picture's left edge,
	// where it covers the least of the playfield. Like the picture, the
	// column ignores the safe area at the top and sides. On a phone, the
	// status bar's clock and icons are at the right end of the top edge, away
	// from the menu button.
	const bool beside = picture->x >= size + 2 * gap;
	const float x = beside ? (picture->x - size) / 2 : picture->x + gap;
	const float playfield_right = picture->x + picture->w * PLAYFIELD_W / 320.f;

	// With touchButtonsRight set, the stack goes at the right: in the bar
	// there, or at the playfield's right edge, where the status panel
	// begins.
	float stack_x = x;
	if (touchButtonsRight)
		stack_x = beside ? output_w - x - size : playfield_right - gap - size;

	// Over the picture, the lowest button ends half a gap above row 184 of
	// the game's screen, where the bar under the playfield starts.
	const float above_bar = picture->y + picture->h * 184 / 200.f - gap / 2;

	// Each button has a gap under it, so the lowest button ends one gap
	// above `stack_bottom`.
	float stack_bottom = safe.y + safe.h;
	if (!beside)
		stack_bottom = SDL_min(stack_bottom, above_bar) + gap;

	button_rects[BUTTON_MENU] = (SDL_FRect){ x, gap, size, size };
	for (int i = 0; i < count && i < 4; ++i)
		button_rects[order[i]] = (SDL_FRect){ stack_x, stack_bottom - (i + 1) * (size + gap), size, size };

	// A fifth button in the column would reach the menu button on a phone,
	// so it goes beside the lowest button, on the side toward the middle of
	// the screen.
	if (count == 5)
		button_rects[order[4]] = (SDL_FRect){ stack_x + (stack_x < output_w / 2.f ? 1 : -1) * (size + gap), stack_bottom - (size + gap), size, size };

	// The cluster replaces the column. It covers a lower corner of the
	// playfield.
	if (stick)
		place_cluster(cluster_at_right ? playfield_right - gap : picture->x + gap, above_bar, cluster_at_right, size);
}

static void push_button_key(int button, bool down)
{
	const SDL_Scancode scancode = button_scancode(button);
	if (scancode == SDL_SCANCODE_UNKNOWN)
		return;

	SDL_Event ev = { .type = down ? SDL_KEYDOWN : SDL_KEYUP };
	ev.key.state = down ? SDL_PRESSED : SDL_RELEASED;
	ev.key.keysym.scancode = scancode;
	SDL_PushEvent(&ev);
}

static void push_mouse_motion(float x, float y)
{
	SDL_Event ev = { .type = SDL_MOUSEMOTION };
	ev.motion.x = (Sint32)x;
	ev.motion.y = (Sint32)y;
	// Whole pixels crossed since the last event, so that fractions of a
	// pixel add up over a slow drag instead of being dropped.
	ev.motion.xrel = (Sint32)x - (Sint32)drag_x;
	ev.motion.yrel = (Sint32)y - (Sint32)drag_y;
	SDL_PushEvent(&ev);

	drag_x = x;
	drag_y = y;
}

static void push_mouse_button(bool down)
{
	SDL_Event ev = { .type = down ? SDL_MOUSEBUTTONDOWN : SDL_MOUSEBUTTONUP };
	ev.button.button = SDL_BUTTON_LEFT;
	ev.button.state = down ? SDL_PRESSED : SDL_RELEASED;
	ev.button.x = (Sint32)drag_x;
	ev.button.y = (Sint32)drag_y;
	SDL_PushEvent(&ev);
}

// A quick tap's press and release can reach the game in the same read of its
// events. Most menus check only whether the button is down on each pass of
// their loop, so they would miss that tap. So a release waits until its press
// is this old, which is longer than any menu takes between two checks.
enum { SHORTEST_PRESS_MS = 60 };
static Uint32 press_time;
static bool release_waiting;

// A level checks its keys once a tick, so a button's key release also waits
// until its press is SHORTEST_PRESS_MS old. At the slowest game speed a tick
// is longer than that, so while ticks are taking the drag, the release also
// waits for the next tick to take it. A tick takes the drag right after it
// checks the keys, before it reads events again.
static Uint32 key_press_time[BUTTON_COUNT];
static unsigned int key_press_take[BUTTON_COUNT];  // drag_takes at the press
static bool key_release_waiting[BUTTON_COUNT];

void ios_touch_poll(void)
{
	const Uint32 now = SDL_GetTicks();

	if (release_waiting && now - press_time >= SHORTEST_PRESS_MS)
	{
		release_waiting = false;
		push_mouse_button(false);
	}

	for (int i = 0; i < BUTTON_COUNT; ++i)
	{
		const bool checked = drag_takes != key_press_take[i] || now - taken_at > TAKEN_RECENTLY_MS;
		if (key_release_waiting[i] && now - key_press_time[i] >= SHORTEST_PRESS_MS && checked)
		{
			key_release_waiting[i] = false;
			push_button_key(i, false);
		}
	}
}

bool ios_touch_special_held(void)
{
	// ios_touch_poll delays this button's release as it delays a key release,
	// so that the next tick still reads a short tap.
	return button_shown(BUTTON_SPECIAL) && (button_held[BUTTON_SPECIAL] || key_release_waiting[BUTTON_SPECIAL]);
}

bool ios_touch_shows_special(void)
{
	return button_shown(button_fires_special(BUTTON_REAR_MODE) ? BUTTON_REAR_MODE : BUTTON_SPECIAL);
}

bool ios_touch_fire_on(void)
{
	if (!button_shown(BUTTON_FIRE))
		return true;

	// With a stick, the steering finger only moves the ship. The fire button
	// presses the fire key, which fires the weapons.
	return !touchStick && fire_on;
}

void ios_touch_level_started(void)
{
	fire_on = true;
}

// Adds the way from where the ship has followed the finger to a new position.
static void drag_to(float x, float y)
{
	float dx = x - drag_x, dy = y - drag_y;
	scaleWindowDistanceToScreen(&dx, &dy);
	pending_x += dx;
	pending_y += dy;

	drag_x = x;
	drag_y = y;
}

void ios_touch_battle(bool running)
{
	if (battle == running)
		return;  // a new round started, so keep tracking a finger that's already down

	battle = running;
	swipe_down = false;
	swipe_news = (IosSwipe){ 0 };
}

void ios_touch_show_weapon(const char *name, unsigned int sprite, bool ready)
{
	weapon_name = name;
	weapon_sprite = sprite;
	weapon_ready = ready;
}

IosSwipe ios_touch_take_swipe(void)
{
	IosSwipe swipe = swipe_news;
	swipe.dragging = swipe_down && swipe_drags;
	swipe.resting = swipe_down && !swipe_drags && SDL_GetTicks() - swipe_down_at >= SWIPE_HOLD_MS;
	if (swipe.resting || swipe.tapped)
	{
		Sint32 x = (Sint32)swipe_x, y = (Sint32)swipe_y;
		mapWindowPointToScreen(&x, &y);
		swipe.x = x;
		swipe.y = y;
	}
	swipe_news = (IosSwipe){ 0 };
	return swipe;
}

static void swipe_to(float x, float y)
{
	float dx = x - swipe_x, dy = y - swipe_y;

	if (!swipe_drags)
	{
		if (SDL_sqrtf(dx * dx + dy * dy) < SWIPE_SLOP * pixels_per_point)
			return;
		swipe_drags = true;
		swipe_news.drag_began_up = -dy > SDL_fabsf(dx);
	}
	else
	{
		scaleWindowDistanceToScreen(&dx, &dy);
		swipe_news.dx += dx;
		swipe_news.dy += dy;
	}
	swipe_x = x;
	swipe_y = y;
}

static void end_swipe(void)
{
	swipe_down = false;
	if (swipe_drags)
		swipe_news.drag_ended = true;
	else
		swipe_news.tapped = true;
}

void ios_touch_event(const SDL_TouchFingerEvent *finger)
{
	int output_w, output_h;
	if (SDL_GetRendererOutputSize(SDL_GetRenderer(main_window), &output_w, &output_h) != 0)
		return;

	// SDL reports finger positions as fractions of the window.
	const float x = finger->x * output_w;
	const float y = finger->y * output_h;

#ifdef __TVOS__
	// On tvOS every finger event is a touch on the Siri Remote, and SDL
	// reports each touch as starting at the center of the screen. In a level
	// the touches steer the ship, and steering uses only the distance that
	// the finger moves. Outside a level the game would treat a touch as a
	// click at the center of the screen, so this function handles only
	// SDL_FINGERUP. SDL_FINGERUP ends a drag that began in a level.
	if (!mouseRelativeEnabled && finger->type != SDL_FINGERUP)
		return;
#endif

	switch (finger->type)
	{
	case SDL_FINGERDOWN:
		for (int i = 0; i < BUTTON_COUNT; ++i)
		{
			if (button_shown(i) && !button_held[i] && button_touched(i, x, y))
			{
				button_held[i] = true;
				button_finger[i] = finger->fingerId;
				if (i == BUTTON_FIRE && !touchStick)
					fire_on = !fire_on;
				if (key_release_waiting[i])
				{
					key_release_waiting[i] = false;
					push_button_key(i, false);
				}
				push_button_key(i, true);
				key_press_time[i] = SDL_GetTicks();
				key_press_take[i] = drag_takes;
				return;
			}
		}

		if (battle)
		{
			if (!swipe_down)
			{
				swipe_down = true;
				swipe_drags = false;
				swipe_finger = finger->fingerId;
				swipe_x = x;
				swipe_y = y;
				swipe_down_at = SDL_GetTicks();
			}
			else
			{
				swipe_news.second_tapped = true;
			}
		}
		else if (!dragging)
		{
			dragging = true;
			drag_finger = finger->fingerId;

			// Move the pointer here without reporting motion, then press.
			drag_x = x;
			drag_y = y;

			stick_x = knob_x = x;
			stick_y = knob_y = y;

			// While ticks are reading the drag, the ship is still on its
			// way to where the last drag left it, and it's drawn ahead of
			// the game's position. Keep that distance so it doesn't jump
			// back. Otherwise the distance is left from before a pause or
			// from another level.
			if (SDL_GetTicks() - taken_at > TAKEN_RECENTLY_MS)
				pending_x = pending_y = 0;
			if (release_waiting)
			{
				release_waiting = false;
				push_mouse_button(false);
			}
			push_mouse_motion(x, y);
			push_mouse_button(true);
			press_time = SDL_GetTicks();
		}
		break;

	case SDL_FINGERMOTION:
		if (swipe_down && finger->fingerId == swipe_finger)
			swipe_to(x, y);
		else if (dragging && finger->fingerId == drag_finger)
		{
			// In a level, each tick reads where the finger is instead.
			if (!mouseRelativeEnabled)
			{
				drag_x = x;
				drag_y = y;
				push_mouse_motion(x, y);
			}
		}
		break;

	case SDL_FINGERUP:
		for (int i = 0; i < BUTTON_COUNT; ++i)
		{
			if (button_held[i] && finger->fingerId == button_finger[i])
			{
				button_held[i] = false;
				key_release_waiting[i] = true;
				ios_touch_poll();
				return;
			}
		}

		if (swipe_down && finger->fingerId == swipe_finger)
		{
			end_swipe();
		}
		else if (dragging && finger->fingerId == drag_finger)
		{
			if (mouseRelativeEnabled)
				drag_to(x, y);

			dragging = false;
			release_waiting = true;
			ios_touch_poll();
		}
		break;
	}
}

// The farthest the ship is drawn from the game's position for it, in game
// pixels. The game's position catches up by at most MAX_DRAG a tick, and the
// game works out shots and hits from that position.
enum { MAX_LEAD = 2 * MAX_DRAG };

static int take_drag(float *pending, int min, int max)
{
	const int wanted = SDL_clamp((int)*pending, -MAX_DRAG, MAX_DRAG);
	const int allowed = SDL_clamp(wanted, min, max);

	// At the edge of the playfield, forget the rest of the drag so that the
	// ship turns back as soon as the finger does.
	if (allowed != wanted)
		*pending = 0;
	else
		*pending -= allowed;

	return allowed;
}

void ios_touch_take_drag(int min_x, int max_x, int min_y, int max_y, int *dx, int *dy)
{
	// The system holds touches until the game asks for events, and the game
	// last asked a whole tick ago. Ask now, so that the newest position
	// recorded is at most one delivery old. The events themselves wait in
	// SDL's queue for the game to handle later in the tick.
	SDL_PumpEvents();

	// Finger events only say where the finger was when the game last asked,
	// which is a different length of time ago on each tick.
	const double time = finger_tick_time(CACurrentMediaTime(), delayTime(frameCountMax) / 1000.0);

	int output_w = 0, output_h = 0;
	float x = 0, y = 0;
	const bool finger_read = dragging && finger_position(drag_finger, time, &x, &y) &&
	                         SDL_GetRendererOutputSize(SDL_GetRenderer(main_window), &output_w, &output_h) == 0;

	if (stick_steers())
	{
		// The farther the finger is from the stick's center, the faster the
		// ship moves. The ship stops when the finger lifts.
		int speed_x = 0, speed_y = 0;
		if (finger_read)
		{
			const float radius = STICK_RADIUS * pixels_per_point;
			const float from_x = x * output_w - stick_x, from_y = y * output_h - stick_y;
			const float distance = SDL_sqrtf(from_x * from_x + from_y * from_y);
			stick_speed(from_x, from_y, radius, STICK_MAX_SPEED, &speed_x, &speed_y);

			// When the finger is past the stick's edge, move the stick's
			// center toward the finger until the finger is on the edge.
			if (distance > radius)
			{
				stick_x += from_x * (1 - radius / distance);
				stick_y += from_y * (1 - radius / distance);
			}
			knob_x = x * output_w;
			knob_y = y * output_h;
		}

		pending_x = pending_y = 0;
		*dx = SDL_clamp(speed_x, min_x, max_x);
		*dy = SDL_clamp(speed_y, min_y, max_y);
	}
	else
	{
		if (finger_read)
		{
			drag_to(x * output_w, y * output_h);

			// With TYRIAN_INTERP_CHECK set, report how the reads are going.
			static int check = -1;
			static unsigned int reads, short_reads;
			if (check == -1)
				check = SDL_getenv("TYRIAN_INTERP_CHECK") != NULL;
			if (check && ++reads % 100 == 0)
			{
				fprintf(stderr, "drag: reads the finger %.1f ms back, %u of 100 reads may be short\n",
				        finger_lag() * 1000, finger_short_reads - short_reads);
				short_reads = finger_short_reads;
			}
		}

		*dx = take_drag(&pending_x, min_x, max_x);
		*dy = take_drag(&pending_y, min_y, max_y);
	}

	taken = (SDL_Point){ *dx, *dy };
	room_min = (SDL_Point){ min_x - *dx, min_y - *dy };
	room_max = (SDL_Point){ max_x - *dx, max_y - *dy };
	taken_at = SDL_GetTicks();
	++drag_takes;
}

void ios_touch_restart_drag(void)
{
	int output_w, output_h;
	float x, y;

	pending_x = pending_y = 0;

	if (dragging && finger_position(drag_finger, CACurrentMediaTime(), &x, &y) &&
	    SDL_GetRendererOutputSize(SDL_GetRenderer(main_window), &output_w, &output_h) == 0)
	{
		drag_x = x * output_w;
		drag_y = y * output_h;
	}
}

void ios_touch_lead(float back, float *lead_x, float *lead_y)
{
	*lead_x = *lead_y = 0;

	// No tick reads the drag while the level is paused or ending, or after
	// the ship is gone. The pictures then draw the ship at the game's position.
	// The pictures also draw the ship at the game's position while a stick
	// steers, because the stick sets the ship's speed and the ship doesn't
	// follow the finger's position.
	if (!mouseRelativeEnabled || endLevel || stick_steers() || SDL_GetTicks() - taken_at > TAKEN_RECENTLY_MS)
		return;

	// The system holds touches until the game asks for events, and a tick
	// asks once. Each picture asks too. Otherwise every picture of a tick
	// reads the same finger position, and the ship moves once a tick.
	SDL_PumpEvents();

	float dx = 0, dy = 0;

	// Like a tick, a picture reads where the finger was finger_lag() seconds
	// ago, because a moving finger already has a sample after that time. A
	// read at the current time would return the newest sample, which is a
	// different age for each picture.
	int output_w, output_h;
	float x, y;
	const unsigned int short_reads = finger_short_reads;
	if (dragging && finger_position(drag_finger, CACurrentMediaTime() - finger_lag(), &x, &y) &&
	    SDL_GetRendererOutputSize(SDL_GetRenderer(main_window), &output_w, &output_h) == 0)
	{
		dx = x * output_w - drag_x;
		dy = y * output_h - drag_y;
		scaleWindowDistanceToScreen(&dx, &dy);

		// With TYRIAN_INTERP_CHECK set, report how many pictures read a new
		// finger position.
		static int check = -1;
		static unsigned int pictures, moved;
		static float last_x, last_y;
		if (check == -1)
			check = SDL_getenv("TYRIAN_INTERP_CHECK") != NULL;
		if (check)
		{
			moved += x != last_x || y != last_y;
			last_x = x;
			last_y = y;
			if (++pictures % 400 == 0)
			{
				fprintf(stderr, "lead: %u of 400 pictures in a drag had a new finger position\n", moved);
				moved = 0;
			}
		}
	}
	finger_short_reads = short_reads;  // Count only the ticks' reads.

	// The picture draws the ship this far short of where the latest tick put
	// it. The lead includes that distance, so the ship is drawn where the
	// finger is. When the lead is at its limit, the ship still moves evenly,
	// at the game's speed.
	const float back_x = taken.x * back, back_y = taken.y * back;
	*lead_x = SDL_clamp(pending_x + dx + back_x, SDL_max(room_min.x + back_x, -(float)MAX_LEAD), SDL_min(room_max.x + back_x, (float)MAX_LEAD));
	*lead_y = SDL_clamp(pending_y + dy + back_y, SDL_max(room_min.y + back_y, -(float)MAX_LEAD), SDL_min(room_max.y + back_y, (float)MAX_LEAD));
}

// The icon and caption that a button shows in a level or a Destruct battle. The
// icon is the sprite of the item the button controls. It comes from one of the
// game's sprite sheets and uses the palette the game draws that sheet with. The
// caption goes under the icon.
typedef struct
{
	const Sprite2_array *sheet;
	unsigned int sprite;  // 0 for no icon
	const SDL_Color *palette;
	const char *caption;

	// For a sidekick with limited ammo, the button shows a bar under the
	// caption. `ammo_lit` of the bar's AMMO_BAR_WIDTH columns are lit.
	bool limited_ammo;
	int ammo_lit;

	// True when the icon is a single 12-pixel-wide sprite, like the ones for
	// Destruct's weapons. The button shows that sprite at twice its size. Other
	// icons are made of four such sprites.
	bool small_icon;
} ButtonArt;

// The palettes of the shop and of a level's status panel.
static const SDL_Color *shop_palette(void)
{
	return palettes[pcxpal[1 - 1]];
}

static const SDL_Color *level_palette(void)
{
	return palettes[pcxpal[3 - 1]];
}

enum { AMMO_BAR_WIDTH = 24 };

static ButtonArt sidekick_art(int side, const char *caption)
{
	// In a two-player level, the second ship has the sidekicks.
	const Player *const owner = &player[twoPlayerMode ? 1 : 0];
	const int ammo = owner->sidekick[side].ammo, ammo_max = owner->sidekick[side].ammo_max;

	// The division rounds up, so the bar has at least one lit column while
	// the sidekick has any ammo.
	return (ButtonArt){
		&shopSpriteSheet, options[owner->items.sidekick[side]].itemgraphic, shop_palette(), caption,
		ammo_max > 0, ammo_max > 0 ? (ammo * AMMO_BAR_WIDTH + ammo_max - 1) / ammo_max : 0,
	};
}

static ButtonArt button_art(int button)
{
	const PlayerItems *const items = &player[0].items;
	const ButtonArt special_art = { &spriteSheet10, special[items->special].itemgraphic, level_palette(), "SPECIAL" };

	switch (button)
	{
	case BUTTON_SPECIAL:
		return special_art;
	case BUTTON_LEFT_SIDEKICK:
		return sidekick_art(LEFT_SIDEKICK, "LEFT");
	case BUTTON_RIGHT_SIDEKICK:
		return sidekick_art(RIGHT_SIDEKICK, "RIGHT");
	case BUTTON_FIRE:
	{
		// Item 0 of each kind is "None". The game data assigns it a graphic
		// that isn't an icon, so a button for an empty slot shows only its
		// caption.
		const JE_byte item = items->weapon[FRONT_WEAPON].id;
		return (ButtonArt){ &shopSpriteSheet, item ? weaponPort[item].itemgraphic : 0, shop_palette(), fire_on || touchStick ? "FIRE" : "OFF" };
	}
	case BUTTON_REAR_MODE:
	{
		if (modeButtonFiresSpecial())
			return special_art;
		if (swap_special() != 0)
			return (ButtonArt){ &spriteSheet10, special[swap_special()].itemgraphic, level_palette(), "SWAP" };

		const JE_byte item = rear_items()->weapon[REAR_WEAPON].id;
		const char *const caption = player[0].weapon_mode == 2 ? "MODE 2" : "MODE 1";
		return (ButtonArt){ &shopSpriteSheet, weaponPort[item].itemgraphic, shop_palette(), caption };
	}
	case BUTTON_WEAPON:
		return (ButtonArt){ &destructSpriteSheet, weapon_sprite, palettes[pcxpal[11 - 1]], weapon_name, .small_icon = true };
	default:
		return (ButtonArt){ NULL, 0, NULL, "MENU" };
	}
}

// The art is ART_SIZE game pixels square. Its texture stores each game pixel
// as a block of ART_TEXELS by ART_TEXELS texels, so the renderer's linear
// filtering blurs only the pixels' edges.
enum { ART_SIZE = 40, ART_TEXELS = 4 };

// The widest caption, a Destruct weapon's name, fits in this many columns.
enum { INK_COLUMNS = 80 };

// Returns the smallest rectangle that contains every nonzero pixel in the
// surface's first ART_SIZE rows and INK_COLUMNS columns. The rectangle's width
// is zero when all of those pixels are zero.
static SDL_Rect ink_bounds(const SDL_Surface *surface)
{
	int left = INK_COLUMNS, top = ART_SIZE, right = 0, bottom = 0;

	for (int y = 0; y < ART_SIZE; ++y)
	{
		const Uint8 *const row = (const Uint8 *)surface->pixels + y * surface->pitch;
		for (int x = 0; x < INK_COLUMNS; ++x)
		{
			if (row[x] != 0)
			{
				left = SDL_min(left, x);
				top = SDL_min(top, y);
				right = SDL_max(right, x + 1);
				bottom = SDL_max(bottom, y + 1);
			}
		}
	}

	return (SDL_Rect){ left, top, SDL_max(right - left, 0), SDL_max(bottom - top, 0) };
}

// Copies the pixels of `surface` inside `ink` onto `art`, converting each
// palette index to its color in `palette` and enlarging each pixel to a block
// of `scale` by `scale` texels. It centers `ink` across the art and puts the
// middle of `ink` `middle` game pixels below the art's top edge. The nonzero
// pixels can be anywhere in a sprite's box or a caption's text width, and at
// this size an error of half a pixel is visible.
static void add_to_art(Uint32 *art, const SDL_Surface *surface, SDL_Rect ink, int scale, float middle, const SDL_Color *palette)
{
	const int left = (ART_SIZE * ART_TEXELS - ink.w * scale) / 2;
	const int top = (int)(middle * (float)ART_TEXELS - (float)(ink.h * scale) / 2);

	for (int y = SDL_max(-top, 0); y < ink.h * scale && top + y < ART_SIZE * ART_TEXELS; ++y)
	{
		const Uint8 *const row = (const Uint8 *)surface->pixels + (ink.y + y / scale) * surface->pitch + ink.x;
		for (int x = 0; x < ink.w * scale; ++x)
		{
			const SDL_Color color = palette[row[x / scale]];
			if (row[x / scale] != 0)
				art[(top + y) * ART_SIZE * ART_TEXELS + left + x] = 0xff000000u | color.r << 16 | color.g << 8 | color.b;
		}
	}
}

// The distances in game pixels from the top of the art to the middle of a
// button's icon and to the bottom of its caption. On a button with no icon,
// the caption is centered vertically in the art.
static const float ART_ICON_MIDDLE = 15, ART_CAPTION_BOTTOM = 36;

// Returns a texture of a button's art, and redraws the texture when the art
// has changed. Returns NULL when SDL can't create the texture.
static SDL_Texture *button_art_texture(SDL_Renderer *renderer, int button)
{
	static SDL_Surface *scratch;
	static SDL_Texture *textures[BUTTON_COUNT];
	static ButtonArt drawn[BUTTON_COUNT];
	static Uint32 pixels[ART_SIZE * ART_TEXELS * ART_SIZE * ART_TEXELS];

	const ButtonArt art = button_art(button);
	if (textures[button] != NULL && art.sheet == drawn[button].sheet && art.sprite == drawn[button].sprite && art.caption == drawn[button].caption &&
	    art.limited_ammo == drawn[button].limited_ammo && art.ammo_lit == drawn[button].ammo_lit)
	{
		return textures[button];
	}

	// The sprite code steps down a row by the game screen's width, so the
	// surface it draws on has to be that wide.
	if (scratch == NULL)
		scratch = SDL_CreateRGBSurface(0, VGAScreen->w, ART_SIZE, 8, 0, 0, 0, 0);
	if (textures[button] == NULL)
	{
		textures[button] = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, ART_SIZE * ART_TEXELS, ART_SIZE * ART_TEXELS);
		if (textures[button] != NULL)
		{
			SDL_SetTextureBlendMode(textures[button], SDL_BLENDMODE_BLEND);
			SDL_SetTextureScaleMode(textures[button], SDL_ScaleModeLinear);
		}
	}
	if (scratch == NULL || textures[button] == NULL)
		return NULL;

	memset(pixels, 0, sizeof(pixels));

	bool icon = button == BUTTON_MENU;  // the menu button's three bars are drawn where an icon goes

	if (art.sprite > 0 && art.sheet->data != NULL)
	{
		SDL_FillRect(scratch, NULL, 0);
		if (art.small_icon)
			blit_sprite2(scratch, 0, 0, *art.sheet, art.sprite);
		else
			blit_sprite2x2(scratch, (ART_SIZE - 24) / 2, 2, *art.sheet, art.sprite);

		const SDL_Rect ink = ink_bounds(scratch);
		add_to_art(pixels, scratch, ink, art.small_icon ? 2 * ART_TEXELS : ART_TEXELS, ART_ICON_MIDDLE, art.palette);
		icon = icon || ink.w > 0;
	}

	SDL_FillRect(scratch, NULL, 0);
	JE_outText(scratch, 2, ART_SIZE - 12, art.caption, 15, 6);

	const SDL_Rect ink = ink_bounds(scratch);
	// A caption wider than the art is drawn smaller, so that it fits.
	const int scale = ink.w > ART_SIZE ? ART_SIZE * ART_TEXELS / ink.w : ART_TEXELS;
	add_to_art(pixels, scratch, ink, scale, icon ? ART_CAPTION_BOTTOM - (float)(ink.h * scale) / (2 * ART_TEXELS) : (float)ART_SIZE / 2, shop_palette());

	if (art.limited_ammo)
	{
		// The ammo bar is under the caption and two game pixels tall. It has
		// the colours of the status panel's ammo gauge: colour 124 for the lit
		// columns, and a dark colour of the same hue for the other columns.
		for (int y = (int)(ART_CAPTION_BOTTOM + 1) * ART_TEXELS; y < (int)(ART_CAPTION_BOTTOM + 3) * ART_TEXELS; ++y)
		{
			for (int column = 0; column < AMMO_BAR_WIDTH * ART_TEXELS; ++column)
			{
				const SDL_Color color = level_palette()[column < art.ammo_lit * ART_TEXELS ? 124 : 114];
				pixels[y * ART_SIZE * ART_TEXELS + (ART_SIZE - AMMO_BAR_WIDTH) * ART_TEXELS / 2 + column] = 0xff000000u | color.r << 16 | color.g << 8 | color.b;
			}
		}
	}

	SDL_UpdateTexture(textures[button], NULL, pixels, ART_SIZE * ART_TEXELS * sizeof(*pixels));
	drawn[button] = art;

	return textures[button];
}

// Fills an outline with one color, using triangles that all start at the
// outline's first corner. A straight line from the first corner to every
// other corner must stay inside the outline. stick_segment_outline puts such
// a corner first.
static void fill_outline(SDL_Renderer *renderer, const SDL_FPoint *corners, int count, SDL_Color color)
{
	SDL_Vertex vertices[STICK_DISC_CORNERS];
	int indices[3 * STICK_DISC_CORNERS];

	for (int i = 0; i < count; ++i)
		vertices[i] = (SDL_Vertex){ corners[i], color, { 0, 0 } };
	for (int i = 0; i < count - 2; ++i)
	{
		indices[3 * i] = 0;
		indices[3 * i + 1] = i + 1;
		indices[3 * i + 2] = i + 2;
	}
	SDL_RenderGeometry(renderer, NULL, vertices, count, indices, 3 * (count - 2));
}

// Draws the stick under the steering finger: a ring around the stick's center
// and a knob where the finger is.
static void draw_stick(SDL_Renderer *renderer)
{
	const float radius = STICK_RADIUS * pixels_per_point;
	SDL_FPoint ring[STICK_DISC_CORNERS + 1], knob[STICK_DISC_CORNERS];

	for (int i = 0; i < STICK_DISC_CORNERS; ++i)
	{
		const float angle = (float)i * 2 * (float)M_PI / (float)STICK_DISC_CORNERS;
		ring[i] = (SDL_FPoint){ stick_x + radius * SDL_cosf(angle), stick_y + radius * SDL_sinf(angle) };
		knob[i] = (SDL_FPoint){ knob_x + 0.45f * radius * SDL_cosf(angle), knob_y + 0.45f * radius * SDL_sinf(angle) };
	}
	ring[STICK_DISC_CORNERS] = ring[0];

	fill_outline(renderer, ring, STICK_DISC_CORNERS, (SDL_Color){ 255, 255, 255, 20 });
	fill_outline(renderer, knob, STICK_DISC_CORNERS, (SDL_Color){ 255, 255, 255, 90 });
	SDL_SetRenderDrawColor(renderer, 255, 255, 255, 90);
	SDL_RenderDrawLinesF(renderer, ring, STICK_DISC_CORNERS + 1);
}

void ios_touch_draw(SDL_Renderer *renderer)
{
	SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);

	if (stick_steers() && dragging)
		draw_stick(renderer);

	for (int i = 0; i < BUTTON_COUNT; ++i)
	{
		if (!button_shown(i))
			continue;

		const SDL_FRect rect = button_rects[i];
		const int segment = cluster_segment(i);
		SDL_Color ink = { 255, 255, 255, button_held[i] ? 200 : 90 };

		if (segment >= 0)
		{
			// Draw the button as one of the cluster's segments, with a gap
			// of a few points between it and its neighbors.
			StickPoint corners[6];
			SDL_FPoint outline[7];
			const int count = stick_segment_outline(&cluster, segment, 1.5f * pixels_per_point, corners);
			for (int j = 0; j < count; ++j)
				outline[j] = (SDL_FPoint){ corners[j].x, corners[j].y };
			outline[count] = outline[0];

			fill_outline(renderer, outline, count, (SDL_Color){ 255, 255, 255, button_held[i] ? 70 : 25 });
			SDL_SetRenderDrawColor(renderer, ink.r, ink.g, ink.b, ink.a);
			SDL_RenderDrawLinesF(renderer, outline, count + 1);
		}
		else
		{
			SDL_SetRenderDrawColor(renderer, 255, 255, 255, button_held[i] ? 70 : 25);
			SDL_RenderFillRectF(renderer, &rect);
			SDL_SetRenderDrawColor(renderer, ink.r, ink.g, ink.b, ink.a);
			SDL_RenderDrawRectF(renderer, &rect);
		}

		// In a level or a Destruct battle, each button also shows the item
		// it controls.
		SDL_Texture *const art = mouseRelativeEnabled || battle ? button_art_texture(renderer, i) : NULL;
		const float edge = rect.w / 16;
		const SDL_FRect inside = { rect.x + edge, rect.y + edge, rect.w - 2 * edge, rect.h - 2 * edge };

		if (art != NULL)
		{
			// Dim the fire button's art while the weapons are off. Dim the
			// art of the special weapon or the Destruct weapon while that
			// weapon recharges.
			const bool dim = (i == BUTTON_FIRE && !fire_on && !touchStick) || (button_fires_special(i) && !special_weapon_ready()) ||
			                 (i == BUTTON_WEAPON && !weapon_ready);
			SDL_SetTextureAlphaMod(art, dim ? 150 : 255);
			SDL_RenderCopyF(renderer, art, NULL, &inside);
		}

		if (i == BUTTON_MENU)
		{
			// Draw three bars on a 12x12 grid. They go in the middle of the
			// button, or where an icon goes when the art has a caption.
			const float u = rect.w / 12;
			const float middle = art != NULL ? inside.y + inside.h * ART_ICON_MIDDLE / (float)ART_SIZE : rect.y + rect.h / 2;

			for (int bar = 0; bar < 3; ++bar)
			{
				const SDL_FRect line = { rect.x + 3 * u, middle + (2 * bar - 2.5f) * u, 6 * u, u };
				SDL_RenderFillRectF(renderer, &line);
			}
		}
	}

	SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_NONE);
}
