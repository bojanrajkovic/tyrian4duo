// Calculates the aim when the player drags a finger in Destruct. A vehicle's
// crosshair is `power * 8 + 7` game pixels from its barrel, in the direction
// the barrel points. A drag moves the crosshair as far as the finger moves.
//
//            +  crosshair
//           /
//          /  power * 8 + 7
//         /
//        /  angle
//       o ----------  forward, toward the enemy
//
// This file has no dependencies, so that aim_test.c can run on any machine.

#ifndef AIM_H
#define AIM_H

// Moves the crosshair by `forward` and `up` game pixels, and updates `angle` and
// `power` to match. The angle is in radians. It stays between 0 (level) and just
// under a right angle (straight up), and the power stays between `min_power` and
// `max_power`. When a drag passes a limit, the function ignores the extra
// distance, so the crosshair moves back as soon as the finger changes direction.
void aim_drag(float *angle, float *power, float forward, float up, float min_power, float max_power);

#endif
