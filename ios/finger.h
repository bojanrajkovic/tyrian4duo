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

// Tells how old the newest position in a delivery was when it reached the app,
// and how long the system waits between deliveries. Both are in seconds.
void finger_delivered(double age, double period);

// Gives the finger's position at `time`, between the samples on either side
// of it. After the newest sample the finger is where that sample put it, and
// before the oldest, where that one did. Returns false if the finger has no
// samples.
bool finger_position(long long finger, double time, float *x, float *y);

// Gives the time at which to read the finger for the tick that starts at
// `now`. Ticks start a display refresh early or late, but the times this
// returns are exactly `tick_length` apart for as long as ticks keep coming.
// They are far enough in the past that a moving finger already has a sample
// after them; finger_lag gives how far.
double finger_tick_time(double now, double tick_length);
double finger_lag(void);

// How many times finger_position was asked for a time less than one delivery
// after a finger's newest sample. Such a read can come out short: the finger
// may still be moving, with its next sample not delivered yet.
extern unsigned int finger_short_reads;

#endif // FINGER_H
