// The functions here compute the geometry for steering with a stick. A
// cluster is a fire button with the level's other buttons in a band around it,
// and the stick sets the ship's speed.
//
//    +------+-------+
//    |  1   |   2   |    A cluster with three segments. The band runs along
//    |   +--+-------+    the fire button's left and top sides, and is cut
//    +---+          |    into segments of equal area. Segment 0 is at the
//    | 0 |   fire   |    bottom of the side strip, and the last segment is
//    +---+----------+    at the far end of the top strip.
//
// With four segments, two are on each strip, and a diagonal through the band's
// corner separates the second from the third.
//
// This file has no dependencies, so that stick_test.c can run on any machine.

#ifndef STICK_H
#define STICK_H

#include <stdbool.h>

typedef struct
{
	float x, y;
} StickPoint;

typedef struct
{
	float x, y;       // the fire button's top left corner
	float fire;       // the length of the fire button's sides
	float band;       // the band's thickness
	bool band_right;  // the side strip is at the fire button's right, not its left
	int segments;     // 3 or 4
} StickCluster;

enum
{
	STICK_PIECE_NONE = -1,
	STICK_PIECE_FIRE = -2,
};

// Returns the piece of the cluster that a point is in: a segment's number,
// STICK_PIECE_FIRE, or STICK_PIECE_NONE. A point up to `reach` outside the
// cluster counts as on its edge.
int stick_piece_at(const StickCluster *cluster, float x, float y, float reach);

// Writes the corners of a segment's outline to `corners`, in order around the
// segment, and returns how many there are. A fan of triangles, each from the
// first corner to two consecutive later corners, fills the outline. The
// outline is `inset` away from each neighboring segment and twice `inset` away
// from the fire button.
int stick_segment_outline(const StickCluster *cluster, int segment, float inset, StickPoint corners[6]);

// Returns the middle of the square where a segment shows its icon and
// caption. The square's sides are `art` long. A segment that ends at the
// diagonal is narrow at that end, so its square goes at the other end.
StickPoint stick_segment_middle(const StickCluster *cluster, int segment, float art);

// Converts a finger's offset from the stick's center, `dx` and `dy`, to the
// ship's speed on each axis. When the finger is `radius` or farther from the
// center, the speed is `max_speed` in the finger's direction.
void stick_speed(float dx, float dy, float radius, int max_speed, int *speed_x, int *speed_y);

#endif
