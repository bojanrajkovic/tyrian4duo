#include "orientation.h"

// Returns an orientation as quarter turns from portrait, or -1 for a number
// that is not one of the four orientations.
static int quarter(int orientation)
{
	switch (orientation)
	{
	case 1: return 0;
	case 3: return 1;
	case 2: return 2;
	case 4: return 3;
	default: return -1;
	}
}

int orientation_turns(int window, int device)
{
	const int w = quarter(window), d = quarter(device);
	return w < 0 || d < 0 ? -1 : (w - d + 4) % 4;
}

bool orientation_keep_locked(int window, int device, int turns)
{
	const int w = quarter(window), d = quarter(device);
	if (w < 0 || w % 2 == 0)
		return false;  // The app never locks a portrait window.

	// The app computes `turns` from an unlocked window, so it leaves the
	// window unlocked until then.
	if (turns < 0)
		return false;

	// The device lies flat or its orientation is unknown, so keep the lock.
	if (d < 0)
		return true;

	// `wanted` is the window orientation that the system pairs with the
	// device's current orientation. Keep the lock unless `wanted` is the
	// opposite landscape orientation. An even number of quarter turns from
	// portrait is portrait or upside down.
	const int wanted = (d + turns) % 4;
	return wanted == w || wanted % 2 == 0;
}
