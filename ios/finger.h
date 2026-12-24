// Where a finger was at a given time.
//
// The game ticks about 35 times a second and the screen senses a finger 120
// times a second, so a tick gets three or four new positions. A ship that
// jumps to the newest one each tick moves unevenly under a finger that moves
// evenly. Reading the finger at times exactly one tick apart moves the ship
// the same distance every tick.
//
// This file has no dependencies, so that finger_test.c can run on any machine.

#ifndef FINGER_H
#define FINGER_H

#include <stdbool.h>

// Records where the screen sensed a finger and when, in seconds. `first` marks
// the sample that begins a touch: it drops earlier samples with the same
// finger, since the system reuses a finger's identity for later touches.
void finger_sample(long long finger, double time, float x, float y, bool first);

// Gives the finger's position at `time`: between the samples on either side of
// it, or a little past the newest one, in the direction the finger was moving,
// while the screen is still sensing motion. Returns false if the finger has no
// samples.
bool finger_position(long long finger, double time, float *x, float *y);

// Gives the time at which to read the finger for the tick that starts at
// `now`. Ticks start a display refresh early or late, but the times this
// returns are exactly `tick_length` apart for as long as ticks keep coming.
double finger_tick_time(double now, double tick_length);

#endif // FINGER_H
