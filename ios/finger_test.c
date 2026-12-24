// Checks finger.c. Build and run on any machine:
//   cc -o /tmp/finger_test ios/finger.c ios/finger_test.c -lm && /tmp/finger_test

#include "finger.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

// The lengths of the game's ticks at the Normal speed. The Slow speed
// alternates between the two.
static const double tick = 0.02875, long_tick = 0.043125;

// A finger that moves 400 points a second across the screen, sensed once a
// refresh, read by ticks that start on a refresh as the game's do. The ticks'
// lengths alternate between `tick` and `other_tick`. Every third position
// reaches the app a refresh late. Returns the largest difference between two
// ticks in how far they moved the ship beyond what their length calls for.
static double unevenness(bool newest_sample_only, double refresh, double other_tick)
{
	static long long finger = 0x1000;
	++finger;
	const double speed = 400, sensing_delay = 0.003;

	double next_tick = 1, length = tick, read_at_last = 0, shortest = 1e9, longest = -1e9;
	float last_x = 0;
	int ticks = 0;

	for (int frame = 0; frame < 600; ++frame)
	{
		const double now = 1 + frame * refresh;

		// The screen sensed the finger a little before each refresh.
		const int delivered = frame % 3 == 2 ? frame - 1 : frame;
		static int recorded_to;
		if (frame == 0)
			recorded_to = -1;
		for (int i = recorded_to + 1; i <= delivered; ++i)
		{
			const double sensed = 1 + i * refresh - sensing_delay;
			finger_sample(finger, sensed, speed * sensed, 0, i == 0);
			finger_delivered(now - sensed, refresh);
		}
		recorded_to = delivered;
		const double sensed = 1 + delivered * refresh - sensing_delay;

		if (now < next_tick)
			continue;
		next_tick += length;

		const double read_at = newest_sample_only ? sensed : finger_tick_time(now, length);
		const unsigned int short_before = finger_short_reads;
		float x, y;
		assert(finger_position(finger, read_at, &x, &y));
		assert(newest_sample_only || finger_short_reads == short_before);

		// The schedule settles once a tick has started as little late as
		// any will.
		if (++ticks > 40)
		{
			const double moved = x - last_x - speed * length;
			shortest = fmin(shortest, moved);
			longest = fmax(longest, moved);
			// The lag drifts by microseconds as deliveries come in.
			assert(fabs((read_at - read_at_last) - length) < 1e-4 || newest_sample_only);
		}
		last_x = x;
		read_at_last = read_at;
		length = length == tick ? other_tick : tick;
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

	// After its newest sample, a finger is where that sample put it.
	assert(finger_position(1, 10.012, &x, &y) && x == 108 && y == 54);
	assert(finger_position(1, 10.100, &x, &y) && x == 108 && y == 54);

	// A new touch with a reused identity starts from its own first sample.
	finger_sample(1, 20, 300, 300, true);
	assert(finger_position(1, 19.999, &x, &y) && x == 300 && y == 300);

	// More samples than are kept: the newest still answer.
	for (int i = 0; i < 1000; ++i)
		finger_sample(3, 30 + i * 0.008, i, 0, i == 0);
	assert(finger_position(3, 30 + 998.5 * 0.008, &x, &y) && fabsf(x - 998.5f) < 1e-2f);
	assert(finger_position(2, 10.004, &x, &y) == false);  // long gone

	// The lag is the quickest delivery seen, one delivery period, and 3 ms.
	finger_delivered(0.004, 1.0 / 120);
	assert(fabs(finger_lag() - (0.004 + 1.0 / 120 + 0.003)) < 1e-9);

	// Reading the newest sample each tick moves the ship two to five
	// refreshes' worth; reading on the tick schedule moves it the same
	// distance every tick.
	const double before = unevenness(true, 1.0 / 120, tick), after = unevenness(false, 1.0 / 120, tick);
	printf("ship movement per tick varies by %.2f points reading the newest sample, %.4f on the schedule\n", before, after);
	assert(before > 3 && after < 0.05);

	// The schedule holds at the Slow speed on a 60 Hz display, where a tick
	// starts up to 17 ms late and every other tick is half as long again.
	assert(unevenness(false, 1.0 / 60, long_tick) < 0.05);
	assert(unevenness(false, 1.0 / 120, long_tick) < 0.05);

	puts("ok");
	return 0;
}
