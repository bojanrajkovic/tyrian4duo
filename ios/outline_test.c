// Checks outline_mask_fill_gaps in src/sprite.c. Build and run on a Mac:
//   cc -Isrc -Iios/SDL/include -Wl,-dead_strip -o /tmp/outline_test src/sprite.c ios/outline_test.c && /tmp/outline_test
//
// The linker flag drops the rest of sprite.c, which calls SDL and the engine.

#include "sprite.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

// Fills the gaps of the shape in `before`, where '#' is a marked pixel, and
// checks the result against `after`. (left, top) is where the shape's top left
// corner goes in the mask.
static void check(int left, int top, int rows, const char *const *before, const char *const *after)
{
	Uint8 mask[OUTLINE_MASK_WIDTH * OUTLINE_MASK_HEIGHT] = { 0 }, expected[sizeof(mask)] = { 0 };

	for (int row = 0; row < rows; ++row)
	{
		for (int column = 0; before[row][column] != '\0'; ++column)
		{
			const int i = (top + row) * OUTLINE_MASK_WIDTH + left + column;
			mask[i] = before[row][column] == '#';
			expected[i] = after[row][column] == '#';
		}
	}

	outline_mask_fill_gaps(mask);
	assert(memcmp(mask, expected, sizeof(mask)) == 0);
}

int main(void)
{
	// The function fills a hole of any size. This hole is four pixels wide.
	const char *const ring[] = { "######", "#    #", "#    #", "#    #", "#    #", "######" };
	const char *const disc[] = { "######", "######", "######", "######", "######", "######" };
	check(10, 10, 6, ring, disc);

	// The function fills a gap two pixels wide and leaves a gap three pixels
	// wide open.
	const char *const narrow[] = { "#  #", "#  #", "####" }, *const narrow_filled[] = { "####", "####", "####" };
	const char *const wide[] = { "#   #", "#   #", "#####" };
	check(10, 10, 3, narrow, narrow_filled);
	check(10, 10, 3, wide, wide);

	// A gap three pixels wide also stays open when the shape is one pixel from
	// the mask's edge. The sprites in a ship's mask are that close to the edge.
	check(1, 1, 3, wide, wide);
	check(OUTLINE_MASK_WIDTH - 6, OUTLINE_MASK_HEIGHT - 4, 3, wide, wide);

	// An empty mask stays empty.
	check(0, 0, 0, NULL, NULL);

	puts("outline: all checks passed");
	return 0;
}
