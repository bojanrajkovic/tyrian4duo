// The functions here decide when the app asks the system to lock its window's
// orientation, so that the window stays in landscape.
//
// The system locks a window only in the orientation that the window already
// has. So the app releases the lock while the device is held in the landscape
// orientation opposite the window's, and the system then turns the window
// over.
//
// Each orientation is the number that UIKit uses in both UIDeviceOrientation
// and UIInterfaceOrientation: 1 is portrait, 2 is upside down, and 3 and 4 are
// the two landscape orientations. A device also reports 0 while its
// orientation is unknown, and 5 and 6 while it lies flat.
//
// On each screen, the system pairs each device orientation with a window
// orientation. On most screens the two have the same number. On iPhone Duo's
// inner screen the window is a quarter turn from the device: a device in
// portrait has a landscape window. The difference is a number of quarter
// turns, which the app computes from a window that the system has turned to
// match the device.
//
// These functions use only standard C, so orientation_test.c runs on any
// machine.

#ifndef ORIENTATION_H
#define ORIENTATION_H

#include <stdbool.h>

// Returns the number of quarter turns from `device` to `window`, for a window
// that the system has turned to match the device. Returns -1 when the device
// lies flat or its orientation is unknown.
int orientation_turns(int window, int device);

// Returns true while the window is in landscape and the device isn't held in
// the opposite landscape orientation. The app asks the system to lock the
// window's orientation while this function returns true. `turns` is the value
// that orientation_turns returned for this screen. While `turns` is -1 the
// function returns false, because the app can compute `turns` only from an
// unlocked window.
bool orientation_keep_locked(int window, int device, int turns);

#endif
