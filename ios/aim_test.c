// Checks aim.c. Build and run on any machine:
//   cc -o /tmp/aim_test ios/aim.c ios/aim_test.c -lm && /tmp/aim_test

#include "aim.h"

#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>

static bool near(float a, float b)
{
	return fabsf(a - b) < 0.001f;
}

int main(void)
{
	const float right_angle = 1.5707963f;

	// The crosshair moves exactly as far as the finger.
	float angle = 0.5f, power = 3;
	const float x = cosf(angle) * 31, y = sinf(angle) * 31;
	aim_drag(&angle, &power, 4, 6, 1, 5);
	assert(near(cosf(angle) * (power * 8 + 7), x + 4));
	assert(near(sinf(angle) * (power * 8 + 7), y + 6));

	// Dragging back returns to the same aim.
	aim_drag(&angle, &power, -4, -6, 1, 5);
	assert(near(angle, 0.5f) && near(power, 3));

	// A long drag stops at full power, and the next drag back takes effect
	// at once.
	angle = 0, power = 3;
	aim_drag(&angle, &power, 500, 0, 1, 5);
	assert(near(angle, 0) && near(power, 5));
	aim_drag(&angle, &power, -8, 0, 1, 5);
	assert(near(power, 4));

	// The angle stops at level and just short of straight up.
	angle = 0.2f, power = 3;
	aim_drag(&angle, &power, 0, -100, 1, 5);
	assert(near(angle, 0));
	angle = 1.4f, power = 3;
	aim_drag(&angle, &power, -100, 0, 1, 5);
	assert(angle < right_angle && angle > 1.5f);

	// A drag past the barrel sets the lowest power and leaves the angle
	// unchanged.
	angle = 1, power = 1;
	aim_drag(&angle, &power, -100, -100, 1, 5);
	assert(near(angle, 1) && near(power, 1));

	// With equal limits, as for the laser, a drag changes only the angle.
	angle = 0, power = 6;
	aim_drag(&angle, &power, 0, 55, 6, 6);
	assert(near(angle, right_angle / 2) && near(power, 6));

	// A sideways drag at angle 0, as for the jumper, changes only the power.
	angle = 0, power = 3;
	aim_drag(&angle, &power, -8, 0, 1, 5);
	assert(near(angle, 0) && near(power, 2));

	puts("aim: ok");
	return 0;
}
