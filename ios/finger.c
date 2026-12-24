#include "finger.h"

#include <stddef.h>

enum { SAMPLE_COUNT = 128 };  // several ticks' worth for every finger of two hands

typedef struct
{
	long long finger;  // 0 for a dropped sample
	double time;
	float x, y;
} Sample;

static Sample samples[SAMPLE_COUNT];
static unsigned int recorded;  // samples ever recorded; the newest is at (recorded - 1) % SAMPLE_COUNT

// The screen reports a finger only when it moves. Samples this close together
// mean it's moving now, so its path can be continued past the newest sample.
static const double moving_gap = 0.020;

// The farthest past the newest sample that the path is continued. A tick reads
// the finger at most a refresh after the newest sample reached the app.
static const double longest_guess = 0.012;

void finger_sample(long long finger, double time, float x, float y, bool first)
{
	if (first)
	{
		for (int i = 0; i < SAMPLE_COUNT; ++i)
		{
			if (samples[i].finger == finger)
				samples[i].finger = 0;
		}
	}

	samples[recorded++ % SAMPLE_COUNT] = (Sample){ finger, time, x, y };
}

bool finger_position(long long finger, double time, float *x, float *y)
{
	const Sample *newer = NULL;  // the finger's sample after the one being looked at
	bool past_newest = false;

	// From the newest sample back.
	for (unsigned int i = recorded, looked = 0; i > 0 && looked < SAMPLE_COUNT; --i, ++looked)
	{
		const Sample *sample = &samples[(i - 1) % SAMPLE_COUNT];
		if (sample->finger != finger)
			continue;

		if (past_newest)
		{
			// `newer` is the newest sample and this is the one before it.
			const double gap = newer->time - sample->time, ahead = time - newer->time;
			if (gap > 0 && gap <= moving_gap && ahead <= longest_guess)
			{
				*x += (newer->x - sample->x) * (ahead / gap);
				*y += (newer->y - sample->y) * (ahead / gap);
			}
			return true;
		}

		if (sample->time > time)
		{
			newer = sample;
			continue;
		}

		if (newer != NULL)
		{
			const double along = (time - sample->time) / (newer->time - sample->time);
			*x = sample->x + (newer->x - sample->x) * along;
			*y = sample->y + (newer->y - sample->y) * along;
			return true;
		}

		*x = sample->x;
		*y = sample->y;
		newer = sample;
		past_newest = true;
	}

	if (newer == NULL)
		return false;

	if (!past_newest)
	{
		// `time` is before the oldest sample kept.
		*x = newer->x;
		*y = newer->y;
	}
	return true;
}

double finger_tick_time(double now, double tick_length)
{
	static double time;

	time += tick_length;

	// Ticks start up to a refresh late, never early, so the earliest start
	// seen marks the schedule. Start over after a pause.
	if (time > now || time < now - 0.025)
		time = now;

	return time;
}
