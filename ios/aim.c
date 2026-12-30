#include "aim.h"

#include <math.h>

// The game's highest angle.
static const float MAX_ANGLE = 1.5707963f - 0.01f;

void aim_drag(float *angle, float *power, float forward, float up, float min_power, float max_power)
{
	const float reach = *power * 8 + 7;
	const float x = fmaxf(cosf(*angle) * reach + forward, 0), y = fmaxf(sinf(*angle) * reach + up, 0);

	// At the barrel itself the crosshair has no direction, so keep the angle.
	if (x > 0 || y > 0)
		*angle = fminf(atan2f(y, x), MAX_ANGLE);
	*power = fminf(fmaxf((hypotf(x, y) - 7) / 8, min_power), max_power);
}
