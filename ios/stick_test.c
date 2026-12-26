// Checks stick.c. Build and run on any machine:
//   cc -o /tmp/stick_test ios/stick.c ios/stick_test.c -lm && /tmp/stick_test

#include "stick.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>

// Returns whether a point is inside an outline, by counting the outline's
// edges that a line from the point to the right crosses.
static bool inside(const StickPoint *corners, int count, float x, float y)
{
	bool in = false;
	for (int i = 0, j = count - 1; i < count; j = i++)
	{
		const StickPoint a = corners[i], b = corners[j];
		if ((a.y > y) != (b.y > y) && x < a.x + (b.x - a.x) * (y - a.y) / (b.y - a.y))
			in = !in;
	}
	return in;
}

static float area(const StickPoint *corners, int count)
{
	float twice = 0;
	for (int i = 0, j = count - 1; i < count; j = i++)
		twice += corners[j].x * corners[i].y - corners[i].x * corners[j].y;
	return fabsf(twice) / 2;
}

// stick_piece_at returns a segment's number for the points inside that
// segment's outline, and STICK_PIECE_FIRE for the points inside the fire
// button's square.
static void test_touch_matches_outline(const StickCluster *cluster)
{
	StickPoint outlines[4][6];
	int counts[4];
	for (int i = 0; i < cluster->segments; ++i)
		counts[i] = stick_segment_outline(cluster, i, 0, outlines[i]);

	const float left = cluster->x - (cluster->band_right ? 0 : cluster->band);
	const float top = cluster->y - cluster->band, e = cluster->band + cluster->fire;
	int checked = 0;

	// The step and the offset keep the points off the outlines' edges, where
	// either neighbor is a correct answer.
	for (float y = top - 9.63f; y < top + e + 10; y += 0.77f)
	{
		for (float x = left - 9.63f; x < left + e + 10; x += 0.77f)
		{
			const int piece = stick_piece_at(cluster, x, y, 0);
			const bool in_fire = x >= cluster->x && x < cluster->x + cluster->fire && y >= cluster->y && y < cluster->y + cluster->fire;

			assert((piece == STICK_PIECE_FIRE) == in_fire);
			for (int i = 0; i < cluster->segments; ++i)
				assert((piece == i) == inside(outlines[i], counts[i], x, y));
			++checked;
		}
	}
	assert(checked > 10000);
}

static void test_segments_have_equal_areas(const StickCluster *cluster)
{
	const float each = cluster->band * (2 * cluster->fire + cluster->band) / cluster->segments;
	for (int i = 0; i < cluster->segments; ++i)
	{
		StickPoint corners[6];
		const int count = stick_segment_outline(cluster, i, 0, corners);
		assert(fabsf(area(corners, count) - each) < 0.01f * each);
	}
}

// An inset outline and the middle of the segment's icon are both inside the
// segment.
static void test_inset_outline_stays_in_segment(const StickCluster *cluster)
{
	for (int i = 0; i < cluster->segments; ++i)
	{
		StickPoint corners[6];
		const int count = stick_segment_outline(cluster, i, 2, corners);
		float x = 0, y = 0;
		for (int j = 0; j < count; ++j)
		{
			x += corners[j].x / count;
			y += corners[j].y / count;
		}
		for (int j = 0; j < count; ++j)
		{
			// A point just inside each corner, toward the outline's middle.
			const float px = corners[j].x + (x - corners[j].x) * 0.02f, py = corners[j].y + (y - corners[j].y) * 0.02f;
			assert(stick_piece_at(cluster, px, py, 0) == i);
		}

		const StickPoint middle = stick_segment_middle(cluster, i, 0.85f * cluster->band);
		assert(stick_piece_at(cluster, middle.x, middle.y, 0) == i);
	}
}

static void test_reach_widens_only_outer_edges(void)
{
	const StickCluster cluster = { 100, 100, 80, 40, false, 3 };

	assert(stick_piece_at(&cluster, 55, 170, 0) == STICK_PIECE_NONE);
	assert(stick_piece_at(&cluster, 55, 170, 10) == 0);
	assert(stick_piece_at(&cluster, 185, 185, 10) == STICK_PIECE_FIRE);
	assert(stick_piece_at(&cluster, 195, 185, 10) == STICK_PIECE_NONE);
	assert(stick_piece_at(&cluster, 170, 55, 10) == 2);
}

static void test_stick_speed(void)
{
	int x, y;

	stick_speed(0, 0, 40, 8, &x, &y);
	assert(x == 0 && y == 0);

	// A resting finger doesn't move the ship.
	stick_speed(2, -2, 40, 8, &x, &y);
	assert(x == 0 && y == 0);

	stick_speed(20, 0, 40, 8, &x, &y);
	assert(x == 4 && y == 0);

	stick_speed(0, -40, 40, 8, &x, &y);
	assert(x == 0 && y == -8);

	// Past the ring's edge, the speed stays at its maximum.
	stick_speed(-300, 0, 40, 8, &x, &y);
	assert(x == -8 && y == 0);

	// The ship moves no faster diagonally than along one axis.
	stick_speed(100, 100, 40, 8, &x, &y);
	assert(x == 6 && y == 6);
}

int main(void)
{
	for (int segments = 3; segments <= 4; ++segments)
	{
		for (int band_right = 0; band_right <= 1; ++band_right)
		{
			const StickCluster cluster = { 311.5f, 207.25f, 83.2f, 46.1f, band_right, segments };
			test_touch_matches_outline(&cluster);
			test_segments_have_equal_areas(&cluster);
			test_inset_outline_stays_in_segment(&cluster);
		}
	}
	test_reach_widens_only_outer_edges();
	test_stick_speed();

	puts("stick: ok");
	return 0;
}
