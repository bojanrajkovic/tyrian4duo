#include "finger.h"

#include <math.h>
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

// The youngest that a delivery's newest sample has been, which is how long the
// system takes to deliver a position it has just sensed. It starts high and
// comes down to what deliveries show.
#define SLOWEST_DELIVERY 0.030
static double freshest = SLOWEST_DELIVERY;
static double delivery_period = 1.0 / 60;

unsigned int finger_short_reads;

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

void finger_delivered(double age, double period)
{
	delivery_period = period;

	// Most deliveries wait for the game to ask for events and so are older
	// than this. Drift up slowly in case the system has become slower, but no
	// further than the starting value. A session on the phone had every age
	// above 100 ms while the controls felt normal, so an age that large says
	// more about the measurement than about the finger.
	if (age < freshest)
		freshest = age;
	else
		freshest = fmin(freshest + 0.00002, SLOWEST_DELIVERY);
}

bool finger_position(long long finger, double time, float *x, float *y)
{
	const Sample *newer = NULL;  // the finger's sample after the one being looked at

	// From the newest sample back.
	for (unsigned int i = recorded, looked = 0; i > 0 && looked < SAMPLE_COUNT; --i, ++looked)
	{
		const Sample *sample = &samples[(i - 1) % SAMPLE_COUNT];
		if (sample->finger != finger)
			continue;

		if (sample->time > time)
		{
			newer = sample;
			continue;
		}

		*x = sample->x;
		*y = sample->y;

		if (newer != NULL)
		{
			const double along = (time - sample->time) / (newer->time - sample->time);
			*x += (newer->x - sample->x) * along;
			*y += (newer->y - sample->y) * along;
		}
		else if (time - sample->time < delivery_period)
		{
			++finger_short_reads;
		}
		return true;
	}

	if (newer == NULL)
		return false;

	// `time` is before the oldest sample kept.
	*x = newer->x;
	*y = newer->y;
	return true;
}

double finger_lag(void)
{
	// A sample can be a whole delivery older than the freshest when the game
	// asks. The rest covers the spread in how long a delivery takes.
	return freshest + delivery_period + 0.003;
}

double finger_tick_time(double now, double tick_length)
{
	static double time, last_length;

	time += tick_length;

	// Ticks start up to a refresh late, never early, so the earliest start
	// seen marks the schedule. When a short tick follows a long one,
	// as at the Slow game speed, the schedule also runs behind by the
	// difference between the two ticks' lengths. Start over after a pause.
	if (time > now || time < now - 0.025 - fabs(tick_length - last_length))
		time = now;
	last_length = tick_length;

	return time - finger_lag();
}
