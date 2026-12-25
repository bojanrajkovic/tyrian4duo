// Plays the haptics for the level events that IosHaptic lists.

#import <UIKit/UIKit.h>

#include "config.h"
#include "ios.h"
#include "replay.h"
#include "varz.h"

void ios_haptic(IosHaptic haptic)
{
	// Returns early in a demo, where the game flies the ship, and during a
	// replay, which the app runs with drawing switched off.
	if (!hapticsEnabled || play_demo || ios_replay_restoring())
		return;

	static UIImpactFeedbackGenerator *light, *heavy;
	static UINotificationFeedbackGenerator *notification;
	if (light == nil)
	{
		light = [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleLight];
		heavy = [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleHeavy];
		notification = [[UINotificationFeedbackGenerator alloc] init];
	}

	switch (haptic)
	{
	case IOS_HAPTIC_PICKUP:
		[light impactOccurred];
		break;
	case IOS_HAPTIC_HULL_HIT:
		[heavy impactOccurred];
		break;
	case IOS_HAPTIC_SHIP_LOST:
		[notification notificationOccurred:UINotificationFeedbackTypeError];
		break;
	}
}
