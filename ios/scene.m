// SDL2 predates the UIScene app lifecycle, and iOS 27 kills an app at launch
// that hasn't adopted it. This file supplies the scene delegate that Info.plist
// names, forwards its lifecycle calls to SDL, and moves SDL's window into the
// scene so that it appears.
//
// shortcut: glue for SDL2's missing scene support, delete if the engine moves to SDL3.

#import <UIKit/UIKit.h>
#import <UIKit/UIGestureRecognizerSubclass.h>

#include "finger.h"
#include "ios.h"

#include "SDL_syswm.h"

#include <stdatomic.h>

static UIWindowScene *connectedScene;

// Where the screen keyboard is, or will be once it has finished moving, in
// the screen's coordinates. It's off the screen when hidden.
static CGRect keyboardFrame;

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

// SDL reads the interface's orientation from UIApplication's
// statusBarOrientation, and UIKit reports it only for an app without scenes.
// SDL then assumes portrait and gives its view a portrait shape each time the
// app becomes active. This subclass returns the scene's orientation, and
// Info.plist sets it as the app's principal class.
@interface TyrianApplication : UIApplication
@end

@implementation TyrianApplication

- (UIInterfaceOrientation)statusBarOrientation
{
	return connectedScene.effectiveGeometry.interfaceOrientation;
}

@end

// iPhone Duo stacks the clock and status icons in a bar down one side of the
// screen, where they cover a corner of the picture. With the bar disabled, the
// system puts them in a row along the top edge. The system reads the setting
// from the window's root view controller, which is SDL's, so this category
// adds the method to SDL's class.
@interface SDL_uikitviewcontroller : UIViewController
@end

@implementation SDL_uikitviewcontroller (HorizontalStatusBar)

- (UIVerticalBarBehavior)preferredVerticalBarBehavior API_AVAILABLE(ios(27.1))
{
	return UIVerticalBarBehaviorDisabled;
}

@end

// Records when the screen sensed each finger position. SDL's finger events
// carry the time the game asked for events instead, which is once a tick.
// A recognizer that never recognizes anything sees every touch in its view
// and leaves them all for the view.
@interface TyrianFingerRecorder : UIGestureRecognizer
@end

@implementation TyrianFingerRecorder

- (void)record:(NSSet<UITouch *> *)touches event:(UIEvent *)event first:(BOOL)first
{
	const CGSize size = self.view.bounds.size;
	NSTimeInterval newest = 0;

	for (UITouch *touch in touches)
	{
		newest = MAX(newest, touch.timestamp);

		// One event can hold several positions sensed since the last one.
		for (UITouch *sample in [event coalescedTouchesForTouch:touch] ?: @[ touch ])
		{
			const CGPoint point = [sample locationInView:self.view];
			// SDL names a finger by its touch's address, and gives its
			// position as a fraction of the view.
			finger_sample((long long)(size_t)touch, sample.timestamp, point.x / size.width, point.y / size.height, first);
		}
	}

	// The system delivers touches once for each refresh of the display.
	finger_delivered(CACurrentMediaTime() - newest, 1.0 / connectedScene.screen.maximumFramesPerSecond);
}

- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event { [self record:touches event:event first:YES]; }
- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event { [self record:touches event:event first:NO]; }
- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event { [self record:touches event:event first:NO]; }

@end

// Reports each display refresh to the game's thread, which is busy in its own
// loop and doesn't run the main run loop for a display link to call into.
@interface TyrianFrameClock : NSObject
@end

static dispatch_semaphore_t frameSignal;
static _Atomic double frameTime;

@implementation TyrianFrameClock

- (void)frame:(CADisplayLink *)link
{
	frameTime = link.targetTimestamp;
	dispatch_semaphore_signal(frameSignal);
}

- (void)run:(CADisplayLink *)link
{
	[link addToRunLoop:NSRunLoop.currentRunLoop forMode:NSDefaultRunLoopMode];
	[NSRunLoop.currentRunLoop run];
}

@end

static void start_frame_clock(void)
{
	frameSignal = dispatch_semaphore_create(0);

	TyrianFrameClock *clock = [[TyrianFrameClock alloc] init];

	// The scene's display link follows the scene from one display to another.
	CADisplayLink *link;
	if (@available(iOS 27.0, *))
		link = [connectedScene displayLinkWithTarget:clock selector:@selector(frame:)];
	else
		link = [CADisplayLink displayLinkWithTarget:clock selector:@selector(frame:)];

	// Ask for the display's fastest rate. Info.plist must also set
	// CADisableMinimumFrameDurationOnPhone, or an iPhone stays at 60 Hz.
	link.preferredFrameRateRange = CAFrameRateRangeMake(80, 120, 120);

	[NSThread detachNewThreadSelector:@selector(run:) toTarget:clock withObject:link];

	printf("display refreshes at up to %ld Hz\n", (long)connectedScene.screen.maximumFramesPerSecond);
}

bool ios_wait_frame(double *time)
{
	// Wait for the next refresh, not one that passed while the game was busy.
	while (dispatch_semaphore_wait(frameSignal, DISPATCH_TIME_NOW) == 0)
		;

	if (dispatch_semaphore_wait(frameSignal, dispatch_time(DISPATCH_TIME_NOW, 100 * NSEC_PER_MSEC)) != 0)
		return false;

	*time = frameTime;
	return true;
}

void ios_fit_view(SDL_Window *window)
{
	SDL_SysWMinfo info;
	SDL_VERSION(&info.version);
	if (!SDL_GetWindowWMInfo(window, &info))
		return;

	UIView *view = info.info.uikit.window.rootViewController.view;
	if (view.superview == nil || CGRectEqualToRect(view.frame, view.superview.bounds))
		return;

	SDL_Log("view was %gx%g in a %gx%g window", view.frame.size.width, view.frame.size.height,
	        view.superview.bounds.size.width, view.superview.bounds.size.height);
	view.frame = view.superview.bounds;

	// Gives the renderer's output its new size before the next picture.
	[view layoutIfNeeded];
}

// SDL sizes its view from the screen each time the app becomes active, as it
// does when Notification Center closes, and reports the new size at once.
// Putting the size right here means the wrong one is never shown, even on a
// screen that the game doesn't redraw until it's touched.
static int fit_view_when_resized(void *window, SDL_Event *event)
{
	if (event->type == SDL_WINDOWEVENT && event->window.event == SDL_WINDOWEVENT_RESIZED)
		ios_fit_view(window);
	return 0;
}

void ios_init_window(SDL_Window *window)
{
	[NSNotificationCenter.defaultCenter addObserverForName:UIKeyboardWillChangeFrameNotification object:nil queue:nil usingBlock:^(NSNotification *note) {
		keyboardFrame = [note.userInfo[UIKeyboardFrameEndUserInfoKey] CGRectValue];
	}];

	// touch.c turns touches into mouse events itself.
	SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
	// Otherwise tilting the phone steers the ship, because SDL offers the
	// accelerometer as a joystick.
	SDL_SetHint(SDL_HINT_ACCELEROMETER_AS_JOYSTICK, "0");
	// A drag that starts at the bottom edge moves the ship. Without this it
	// also starts the swipe that leaves the app.
	SDL_SetHint(SDL_HINT_IOS_HIDE_HOME_INDICATOR, "2");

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

	TyrianFingerRecorder *recorder = [[TyrianFingerRecorder alloc] init];
	recorder.cancelsTouchesInView = NO;
	recorder.delaysTouchesEnded = NO;
	[info.info.uikit.window addGestureRecognizer:recorder];

	SDL_AddEventWatch(fit_view_when_resized, window);

	start_frame_clock();
}

float ios_window_edges(SDL_Window *window, float *top, float *left, float *bottom, float *right, float *keyboard)
{
	*top = *left = *bottom = *right = *keyboard = 0;

	SDL_SysWMinfo info;
	SDL_VERSION(&info.version);
	if (!SDL_GetWindowWMInfo(window, &info))
		return 1;

	UIWindow *uiwindow = info.info.uikit.window;
	UIView *view = uiwindow.rootViewController.view;

	const UIEdgeInsets insets = uiwindow.safeAreaInsets;
	*top = insets.top;
	*left = insets.left;
	*bottom = insets.bottom;
	*right = insets.right;

	const CGRect covered = CGRectIntersection(uiwindow.bounds, [uiwindow convertRect:keyboardFrame fromCoordinateSpace:uiwindow.screen.coordinateSpace]);
	if (!CGRectIsNull(covered))
		*keyboard = covered.size.height;

	return view.contentScaleFactor;
}
