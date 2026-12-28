#include "stick.h"

#include <math.h>

// The functions here work in the cluster's own coordinates: `u` runs from the
// band's outer edge across the side strip toward the fire button, and `v` runs
// down from the band's top edge. Both go from 0 to extent().
//
// A point in the band also has a coordinate `s`, which is its distance along
// the band's center line from the bottom of the side strip. The line turns at
// the band's corner, halfway along, and ends at the far end of the top strip.

static const float EPSILON = 0.01f;

static float extent(const StickCluster *cluster)
{
	return cluster->band + cluster->fire;
}

static float band_length(const StickCluster *cluster)
{
	return 2 * cluster->fire + cluster->band;
}

static StickPoint from_local(const StickCluster *cluster, float u, float v)
{
	const float left = cluster->x - cluster->band, right = cluster->x + cluster->fire + cluster->band;
	return (StickPoint){ cluster->band_right ? right - u : left + u, cluster->y - cluster->band + v };
}

int stick_piece_at(const StickCluster *cluster, float x, float y, float reach)
{
	const float e = extent(cluster);
	float u = cluster->band_right ? cluster->x + cluster->fire + cluster->band - x : x - (cluster->x - cluster->band);
	float v = y - (cluster->y - cluster->band);

	if (u < -reach || v < -reach || u >= e + reach || v >= e + reach)
		return STICK_PIECE_NONE;
	u = fminf(fmaxf(u, 0), e);
	v = fminf(fmaxf(v, 0), e);

	if (u >= cluster->band && v >= cluster->band)
		return STICK_PIECE_FIRE;
	if (cluster->segments == 0)
		return STICK_PIECE_NONE;

	// The diagonal through the corner separates the side strip from the top
	// strip. When the number of segments is odd, the middle segment is on
	// both strips.
	const float length = band_length(cluster) / cluster->segments;
	if (v > u)
	{
		const int segment = (int)((e - v) / length);
		const int last_on_side = (cluster->segments - 1) / 2;
		return segment < last_on_side ? segment : last_on_side;
	}
	else
	{
		const int segment = (int)((cluster->fire + u) / length);
		const int first_on_top = cluster->segments / 2;
		return segment < first_on_top ? first_on_top : segment < cluster->segments ? segment : cluster->segments - 1;
	}
}

// Writes the two ends of the cut across the band at `s`: `outer` is on the
// band's outer edge, and `inner` is on the edge beside the fire button. `end`
// is true when the cut ends a segment and false when it begins one, and
// `inset` moves the cut into that segment. The cuts at the band's two ends are
// the cluster's edges and don't move.
static void cut(const StickCluster *cluster, float s, bool end, float inset, StickPoint *outer, StickPoint *inner)
{
	const float e = extent(cluster), total = band_length(cluster);
	const float b = cluster->band - 2 * inset;

	if (fabsf(s - total / 2) < EPSILON)
	{
		// The cut is the diagonal through the band's corner.
		const float d = inset * sqrtf(2);
		*outer = end ? (StickPoint){ 0, d } : (StickPoint){ d, 0 };
		*inner = end ? (StickPoint){ b, b + d } : (StickPoint){ b + d, b };
	}
	else if (s < total / 2)
	{
		const float v = s < EPSILON ? e : e - s + (end ? inset : -inset);
		*outer = (StickPoint){ 0, v };
		*inner = (StickPoint){ b, v };
	}
	else
	{
		const float u = s > total - EPSILON ? e : s - cluster->fire + (end ? -inset : inset);
		*outer = (StickPoint){ u, 0 };
		*inner = (StickPoint){ u, b };
	}
}

int stick_segment_outline(const StickCluster *cluster, int segment, float inset, StickPoint corners[6])
{
	const float total = band_length(cluster), length = total / cluster->segments;
	const float s0 = segment * length, s1 = (segment + 1) * length;
	const float b = cluster->band - 2 * inset;

	// A segment that goes around the band's corner is L-shaped. Its outline
	// starts at the corner beside the fire button, because only from there
	// does a straight line to every other corner stay inside the outline.
	const bool around_corner = s0 < total / 2 - EPSILON && s1 > total / 2 + EPSILON;

	StickPoint outer0, inner0, outer1, inner1;
	cut(cluster, s0, false, inset, &outer0, &inner0);
	cut(cluster, s1, true, inset, &outer1, &inner1);

	StickPoint local[6];
	int count = 0;
	if (around_corner)
		local[count++] = (StickPoint){ b, b };
	local[count++] = inner0;
	local[count++] = outer0;
	if (around_corner)
		local[count++] = (StickPoint){ 0, 0 };
	local[count++] = outer1;
	local[count++] = inner1;

	for (int i = 0; i < count; ++i)
		corners[i] = from_local(cluster, local[i].x, local[i].y);
	return count;
}

StickPoint stick_segment_middle(const StickCluster *cluster, int segment, float art)
{
	const float total = band_length(cluster), length = total / cluster->segments;
	const float s0 = segment * length, s1 = (segment + 1) * length;
	const float half = cluster->band / 2;

	if (s0 < total / 2 - EPSILON && s1 > total / 2 + EPSILON)
		return from_local(cluster, half, half);

	// A segment that ends at the diagonal is narrow there. Its square goes
	// in the middle of the part that is clear of the band's corner, or at
	// the segment's other end when that part is shorter than the square.
	float s = (s0 + s1) / 2;
	if (fabsf(s1 - total / 2) < EPSILON)
		s = fmaxf(s0 + (s1 - half - s0) / 2, s0 + art / 2);
	else if (fabsf(s0 - total / 2) < EPSILON)
		s = fminf(s1 - (s1 - s0 - half) / 2, s1 - art / 2);

	if (s < total / 2)
		return from_local(cluster, half, extent(cluster) - s);
	return from_local(cluster, s - cluster->fire, half);
}

void stick_speed(float dx, float dy, float radius, int max_speed, int *speed_x, int *speed_y)
{
	const float distance = hypotf(dx, dy);
	const float scale = (float)max_speed / (distance > radius ? distance : radius);

	*speed_x = (int)lroundf(dx * scale);
	*speed_y = (int)lroundf(dy * scale);
}
