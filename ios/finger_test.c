// Checks finger.c. Build and run on any machine:
//   cc -o /tmp/finger_test ios/finger.c ios/finger_test.c -lm && /tmp/finger_test

#include "finger.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

static const double refresh = 1.0 / 120, tick = 0.02875;

// A finger that moves 400 points a second across the screen, sensed once a
// refresh, read by ticks that start on a refresh as the game's do. Returns the
// largest difference between how far two ticks moved the ship.
static double unevenness(bool newest_sample_only)
{
	const long long finger = 0x1000 + newest_sample_only;
	const double speed = 400, sensing_delay = 0.003;

	double next_tick = 1, read_at_last = 0, shortest = 1e9, longest = 0;
	float last_x = 0;
	int ticks = 0;

	for (int frame = 0; frame < 600; ++frame)
	{
		const double now = 1 + frame * refresh;

		// The screen sensed the finger a little before this refresh.
		const double sensed = now - sensing_delay;
		finger_sample(finger, sensed, speed * sensed, 0, frame == 0);

		if (now < next_tick)
			continue;
		next_tick += tick;

		const double read_at = newest_sample_only ? sensed : finger_tick_time(now, tick);
		float x, y;
		assert(finger_position(finger, read_at, &x, &y));

		// The first ticks settle the schedule.
		if (++ticks > 4)
		{
			const double moved = x - last_x;
			shortest = fmin(shortest, moved);
			longest = fmax(longest, moved);
			assert(fabs((read_at - read_at_last) - tick) < 1e-9 || newest_sample_only);
		}
		last_x = x;
		read_at_last = read_at;
	}

	return longest - shortest;
}

int main(void)
{
	float x, y;

	assert(!finger_position(1, 0, &x, &y));

	// Between samples, before the oldest, and at the newest.
	finger_sample(1, 10.000, 100, 50, true);
	finger_sample(2, 10.004, 7, 7, true);  // another finger in between
	finger_sample(1, 10.008, 108, 54, false);
	assert(finger_position(1, 10.002, &x, &y) && fabsf(x - 102) < 1e-3f && fabsf(y - 51) < 1e-3f);
	assert(finger_position(1, 9, &x, &y) && x == 100 && y == 50);
	assert(finger_position(1, 10.008, &x, &y) && x == 108 && y == 54);

	// A moving finger is followed a little past its newest sample.
	assert(finger_position(1, 10.012, &x, &y) && fabsf(x - 112) < 1e-3f && fabsf(y - 56) < 1e-3f);
	// One that hasn't been sensed for a while has stopped.
	assert(finger_position(1, 10.100, &x, &y) && x == 108 && y == 54);
	// So has one whose samples are far apart.
	finger_sample(1, 10.200, 110, 54, false);
	assert(finger_position(1, 10.204, &x, &y) && x == 110);

	// A new touch with a reused identity starts from its own first sample.
	finger_sample(1, 20, 300, 300, true);
	assert(finger_position(1, 19.999, &x, &y) && x == 300 && y == 300);

	// More samples than are kept: the newest still answer.
	for (int i = 0; i < 1000; ++i)
		finger_sample(3, 30 + i * 0.008, i, 0, i == 0);
	assert(finger_position(3, 30 + 998.5 * 0.008, &x, &y) && fabsf(x - 998.5f) < 1e-2f);
	assert(finger_position(2, 10.004, &x, &y) == false);  // long gone

	// Reading the newest sample each tick moves the ship three or four
	// refreshes' worth; reading on the tick schedule moves it the same
	// distance every tick.
	const double before = unevenness(true), after = unevenness(false);
	printf("ship movement per tick varies by %.2f points reading the newest sample, %.4f on the schedule\n", before, after);
	assert(before > 3 && after < 0.01);

	puts("ok");
	return 0;
}
