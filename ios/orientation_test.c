// Checks orientation.c. Build and run on any machine:
//   cc -o /tmp/orientation_test ios/orientation.c ios/orientation_test.c && /tmp/orientation_test

#include "orientation.h"

#include <assert.h>
#include <stdio.h>

enum { PORTRAIT = 1, UPSIDE_DOWN = 2, LANDSCAPE_A = 3, LANDSCAPE_B = 4, FLAT = 5 };

int main(void)
{
	// On most screens, a window and its device have the same orientation
	// number.
	const int same = orientation_turns(LANDSCAPE_B, LANDSCAPE_B);
	assert(same == 0);
	assert(orientation_turns(PORTRAIT, PORTRAIT) == same);
	assert(orientation_keep_locked(LANDSCAPE_B, LANDSCAPE_B, same));
	// Keeps the lock when the device turns upright.
	assert(orientation_keep_locked(LANDSCAPE_B, PORTRAIT, same));
	assert(orientation_keep_locked(LANDSCAPE_B, UPSIDE_DOWN, same));
	// Releases the lock when the device flips over.
	assert(!orientation_keep_locked(LANDSCAPE_B, LANDSCAPE_A, same));
	assert(!orientation_keep_locked(LANDSCAPE_A, LANDSCAPE_B, same));

	// On iPhone Duo's inner screen, the system pairs these window and device
	// orientations.
	const int duo = orientation_turns(LANDSCAPE_B, PORTRAIT);
	assert(orientation_turns(PORTRAIT, LANDSCAPE_A) == duo);
	assert(orientation_turns(LANDSCAPE_A, UPSIDE_DOWN) == duo);
	assert(orientation_turns(UPSIDE_DOWN, LANDSCAPE_B) == duo);
	assert(orientation_keep_locked(LANDSCAPE_B, PORTRAIT, duo));
	// Keeps the lock when the device turns upright.
	assert(orientation_keep_locked(LANDSCAPE_B, LANDSCAPE_A, duo));
	assert(orientation_keep_locked(LANDSCAPE_B, LANDSCAPE_B, duo));
	// Releases the lock when the device flips over.
	assert(!orientation_keep_locked(LANDSCAPE_B, UPSIDE_DOWN, duo));
	assert(!orientation_keep_locked(LANDSCAPE_A, PORTRAIT, duo));
	assert(orientation_keep_locked(LANDSCAPE_A, UPSIDE_DOWN, duo));

	// The app never locks a portrait window, whatever the device reports.
	for (int device = 0; device <= 6; ++device)
	{
		assert(!orientation_keep_locked(PORTRAIT, device, same));
		assert(!orientation_keep_locked(UPSIDE_DOWN, device, duo));
	}

	// A landscape window stays locked while the device lies flat and while
	// the device's orientation is unknown.
	assert(orientation_turns(LANDSCAPE_B, FLAT) == -1);
	assert(orientation_turns(LANDSCAPE_B, 0) == -1);
	assert(orientation_keep_locked(LANDSCAPE_B, FLAT, duo));
	assert(orientation_keep_locked(LANDSCAPE_B, 0, same));

	// The app leaves a window unlocked until it has computed the screen's
	// quarter turns.
	assert(!orientation_keep_locked(LANDSCAPE_B, LANDSCAPE_B, -1));
	assert(!orientation_keep_locked(LANDSCAPE_B, FLAT, -1));

	puts("orientation: ok");
	return 0;
}
