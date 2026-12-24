// SDL2 predates the UIScene app lifecycle, and iOS 27 kills an app at launch
// that hasn't adopted it. This file supplies the scene delegate that Info.plist
// names, forwards its lifecycle calls to SDL, and moves SDL's window into the
// scene so that it appears.
//
// shortcut: glue for SDL2's missing scene support, delete if the engine moves to SDL3.

#import <UIKit/UIKit.h>

#include "ios.h"

#include "SDL_syswm.h"

static UIWindowScene *connectedScene;

@interface TyrianSceneDelegate : UIResponder <UIWindowSceneDelegate>
@end

@implementation TyrianSceneDelegate

- (void)scene:(UIScene *)scene willConnectToSession:(UISceneSession *)session options:(UISceneConnectionOptions *)options
{
	connectedScene = (UIWindowScene *)scene;
}

// UIKit stops sending these to the app delegate, where SDL listens, once an
// app has a scene delegate.
- (void)sceneWillResignActive:(UIScene *)scene { SDL_OnApplicationWillResignActive(); }
- (void)sceneDidEnterBackground:(UIScene *)scene { SDL_OnApplicationDidEnterBackground(); }
- (void)sceneWillEnterForeground:(UIScene *)scene { SDL_OnApplicationWillEnterForeground(); }
- (void)sceneDidBecomeActive:(UIScene *)scene { SDL_OnApplicationDidBecomeActive(); }

@end

void ios_init_window(SDL_Window *window)
{
	// touch.c turns touches into mouse events itself.
	SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
	// Otherwise tilting the phone steers the ship, because SDL offers the
	// accelerometer as a joystick.
	SDL_SetHint(SDL_HINT_ACCELEROMETER_AS_JOYSTICK, "0");

	SDL_SysWMinfo info;
	SDL_VERSION(&info.version);
	if (!SDL_GetWindowWMInfo(window, &info))
	{
		SDL_Log("ios_init_window: %s", SDL_GetError());
		return;
	}

	// The game's main() can start before UIKit connects the scene.
	while (connectedScene == nil)
		[[NSRunLoop currentRunLoop] runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];

	info.info.uikit.window.windowScene = connectedScene;
}
