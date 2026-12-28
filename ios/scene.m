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
#include "orientation.h"

#include "SDL_syswm.h"

#include <stdatomic.h>

static UIWindowScene *connectedScene;

#if !TARGET_OS_TV

// Whether the system turns this window with the device whatever orientations
// Info.plist lists, as it does on iPad and on iPhone Duo's inner screen. Such
// a window stays in landscape only while the app has its orientation locked.
// See prefersInterfaceOrientationLocked below.
static bool window_follows_device = false;

// The number of quarter turns from the device's orientation to the window's
// on this screen, or -1 until the app has computed it. See orientation.h.
static int window_turns = -1;

// The size of the window that the two variables above describe.
static CGSize described_window;

// After the device turns, the system turns an unlocked window to match it
// well within this time.
static const int64_t settle_time = NSEC_PER_SEC / 2;

// Tells the system to read prefersInterfaceOrientationLocked from the root
// view controller again.
static void update_orientation_lock(UIWindowScene *scene)
{
	if (@available(iOS 26.0, *))
	{
		// The app computes window_turns from a window that matches the
		// device. An unlocked window matches once the device has been held
		// the same way for settle_time.
		if (window_follows_device && window_turns < 0)
		{
			const UIDeviceOrientation held = UIDevice.currentDevice.orientation;
			dispatch_after(dispatch_time(DISPATCH_TIME_NOW, settle_time), dispatch_get_main_queue(), ^{
				UIWindowSceneGeometry *const geometry = scene.effectiveGeometry;
				if (!window_follows_device || window_turns >= 0 || geometry.isInterfaceOrientationLocked || UIDevice.currentDevice.orientation != held)
					return;

				window_turns = orientation_turns((int)geometry.interfaceOrientation, (int)held);
				if (window_turns >= 0)
					update_orientation_lock(scene);
			});
		}

		for (UIWindow *window in scene.windows)
			[window.rootViewController setNeedsUpdateOfPrefersInterfaceOrientationLocked];
	}
}

// Checks again whether the system turns this window with the device, after
// the window moves to another screen or changes size. To check, it asks the
// system to turn the window to landscape. The system rejects that request
// only for a window that it turns with the device. The request succeeds
// without changing a window that the system keeps in landscape.
static void describe_window(UIWindowScene *scene)
{
	const CGSize size = scene.coordinateSpace.bounds.size;
	const bool same_window = MIN(size.width, size.height) == MIN(described_window.width, described_window.height) &&
	                         MAX(size.width, size.height) == MAX(described_window.width, described_window.height);
	if (!same_window)
	{
		described_window = size;
		window_follows_device = false;
		window_turns = -1;

		UIWindowSceneGeometryPreferencesIOS *const landscape = [[UIWindowSceneGeometryPreferencesIOS alloc] initWithInterfaceOrientations:UIInterfaceOrientationMaskLandscape];
		[scene requestGeometryUpdateWithPreferences:landscape
		                               errorHandler:^(NSError *error) {
			dispatch_async(dispatch_get_main_queue(), ^{
				window_follows_device = true;
				update_orientation_lock(scene);
			});
		}];
	}

	update_orientation_lock(scene);
}

#endif // !TARGET_OS_TV

@interface TyrianSceneDelegate : UIResponder <UIWindowSceneDelegate>
@end

@implementation TyrianSceneDelegate

#if !TARGET_OS_TV
// Updates the lock when the window's geometry changes, because
// prefersInterfaceOrientationLocked depends on the window's orientation.
- (void)windowScene:(UIWindowScene *)windowScene didUpdateEffectiveGeometry:(UIWindowSceneGeometry *)previousEffectiveGeometry API_AVAILABLE(ios(26.0))
{
	UIWindowSceneGeometry *const geometry = windowScene.effectiveGeometry;

	// The system has just turned the window to match the device.
	if (window_follows_device && geometry.interfaceOrientation != previousEffectiveGeometry.interfaceOrientation)
	{
		const int turns = orientation_turns((int)geometry.interfaceOrientation, (int)UIDevice.currentDevice.orientation);
		if (turns >= 0)
			window_turns = turns;
	}

	// The app released the lock because the device is held in the opposite
	// landscape orientation. Ask the system to compare the window's
	// orientation with the device's again, so that it turns the window over.
	// On iPad the system leaves the window as it is until the device turns
	// again.
	if (previousEffectiveGeometry.isInterfaceOrientationLocked && !geometry.isInterfaceOrientationLocked)
	{
		for (UIWindow *window in windowScene.windows)
			[window.rootViewController setNeedsUpdateOfSupportedInterfaceOrientations];
	}

	describe_window(windowScene);
}
#endif

- (void)scene:(UIScene *)scene willConnectToSession:(UISceneSession *)session options:(UISceneConnectionOptions *)options
{
	connectedScene = (UIWindowScene *)scene;

#if !TARGET_OS_TV
	// prefersInterfaceOrientationLocked depends on how the device is held,
	// so update the lock when the device's orientation changes.
	[UIDevice.currentDevice beginGeneratingDeviceOrientationNotifications];
	[NSNotificationCenter.defaultCenter addObserverForName:UIDeviceOrientationDidChangeNotification object:nil queue:NSOperationQueue.mainQueue
	                                            usingBlock:^(NSNotification *notification) { update_orientation_lock(connectedScene); }];
#endif
}

// UIKit stops sending these to the app delegate, where SDL listens, once an
// app has a scene delegate.
- (void)sceneWillResignActive:(UIScene *)scene { SDL_OnApplicationWillResignActive(); }
- (void)sceneDidEnterBackground:(UIScene *)scene { SDL_OnApplicationDidEnterBackground(); }
- (void)sceneWillEnterForeground:(UIScene *)scene { SDL_OnApplicationWillEnterForeground(); }
- (void)sceneDidBecomeActive:(UIScene *)scene
{
	SDL_OnApplicationDidBecomeActive();

#if !TARGET_OS_TV
	// The system resets the lock preference when the app goes to the
	// background, so set it again.
	describe_window((UIWindowScene *)scene);
#endif
}

@end

#if !TARGET_OS_TV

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

// The system reads these settings from the window's root view controller,
// which is SDL's, so this category adds the methods to SDL's class.
@interface SDL_uikitviewcontroller : UIViewController
@end

@implementation SDL_uikitviewcontroller (TyrianSettings)

// iPhone Duo stacks the clock and status icons in a bar down one side of the
// screen, where they cover a corner of the picture. With the bar disabled, the
// system puts them in a row along the top edge.
- (UIVerticalBarBehavior)preferredVerticalBarBehavior API_AVAILABLE(ios(27.1))
{
	return UIVerticalBarBehaviorDisabled;
}

// On iPad and on iPhone Duo's inner screen, the system turns the window with
// the device, whatever orientations Info.plist lists. While this method
// returns YES, the system locks the window in its current orientation. So the
// method returns YES for a landscape window, and the window stays in
// landscape when the device turns upright. It returns NO while the device is
// held in the opposite landscape orientation, so that the system can turn the
// window over. A window that opens in portrait stays in portrait until the
// device first turns. The system rejects a request to turn such a window.
- (BOOL)prefersInterfaceOrientationLocked API_AVAILABLE(ios(26.0))
{
	return window_follows_device &&
	       orientation_keep_locked((int)self.view.window.windowScene.effectiveGeometry.interfaceOrientation, (int)UIDevice.currentDevice.orientation, window_turns);
}

@end

#endif // !TARGET_OS_TV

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
	if (@available(iOS 27.0, tvOS 27.0, *))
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

void ios_match_screen_scale(SDL_Window *window)
{
	SDL_SysWMinfo info;
	SDL_VERSION(&info.version);
	SDL_Renderer *const renderer = SDL_GetRenderer(window);
	CAMetalLayer *const layer = (__bridge CAMetalLayer *)SDL_RenderGetMetalLayer(renderer);
	if (layer == nil || !SDL_GetWindowWMInfo(window, &info))
		return;

	const CGFloat scale = info.info.uikit.window.screen.nativeScale;
	if (layer.contentsScale == scale)
		return;

	layer.contentsScale = scale;
	layer.drawableSize = CGSizeMake(layer.bounds.size.width * scale, layer.bounds.size.height * scale);

	// The renderer's viewport still has the old size.
	SDL_RenderSetViewport(renderer, NULL);
}

void ios_init_window(SDL_Window *window)
{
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

	start_frame_clock();
}

float ios_window_edges(SDL_Window *window, float *top, float *left, float *bottom, float *right)
{
	*top = *left = *bottom = *right = 0;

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

	return view.contentScaleFactor;
}

bool ios_ask_text(const char *title, const char *message, char *text, size_t size)
{
	UIAlertController *const alert = [UIAlertController alertControllerWithTitle:@(title) message:message ? @(message) : nil preferredStyle:UIAlertControllerStyleAlert];

	__block bool answered = false, accepted = false;

	// A block can't capture a C array, so copy `text` into an NSString for
	// the configuration handler.
	NSString *const start = @(text);
#if TARGET_OS_TV
	__block bool done = false;
#endif
	[alert addTextFieldWithConfigurationHandler:^(UITextField *field) {
		field.text = start;
		field.autocapitalizationType = UITextAutocapitalizationTypeAllCharacters;
		field.autocorrectionType = UITextAutocorrectionTypeNo;

#if TARGET_OS_TV
		// On tvOS the player types on a keyboard that fills the screen. Treat
		// its done button as OK, so that the player doesn't have to select OK
		// afterwards.
		[field addAction:[UIAction actionWithHandler:^(UIAction *action) {
			done = true;
		}] forControlEvents:UIControlEventEditingDidEndOnExit];
#endif
	}];

	[alert addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:^(UIAlertAction *action) {
		answered = true;
	}]];
	UIAlertAction *const ok = [UIAlertAction actionWithTitle:@"OK" style:UIAlertActionStyleDefault handler:^(UIAlertAction *action) {
		answered = accepted = true;
	}];
	[alert addAction:ok];
	// The keyboard's Return key triggers the preferred action.
	alert.preferredAction = ok;

#if TARGET_OS_TV
	// By default SDL's view controller keeps the Siri Remote's presses out of
	// UIKit's responder chain. With this hint on, UIKit delivers the presses
	// to the popup.
	SDL_SetHint(SDL_HINT_APPLE_TV_CONTROLLER_UI_EVENTS, "1");
#endif

	// SDL's window is the scene's only window. On tvOS it isn't the key
	// window, and UIKit gives focus and the remote's presses only to a popup
	// in the key window.
	UIWindow *const window = connectedScene.windows.firstObject;
	[window makeKeyWindow];
	[window.rootViewController presentViewController:alert animated:YES completion:nil];

	// UIKit draws the popup and delivers its input from the main thread's run
	// loop. The game's main() runs on the main thread too, so run that loop
	// here until the player answers.
	while (!answered)
	{
		[NSRunLoop.currentRunLoop runMode:NSDefaultRunLoopMode beforeDate:[NSDate dateWithTimeIntervalSinceNow:0.01]];

#if TARGET_OS_TV
		// The popup presents the keyboard. Dismissing the popup while the
		// keyboard is up dismisses only the keyboard, so wait until the
		// keyboard has closed.
		if (done && alert.presentedViewController == nil)
		{
			[alert dismissViewControllerAnimated:YES completion:nil];
			answered = accepted = true;
		}
#endif
	}

#if TARGET_OS_TV
	SDL_SetHint(SDL_HINT_APPLE_TV_CONTROLLER_UI_EVENTS, "0");
#endif

	// While the popup is open, UIKit delivers key events to the popup. SDL
	// never receives the release of the key that opened the popup, and the
	// game would keep waiting for that release. Release every key that SDL
	// still records as pressed.
	SDL_ResetKeyboard();

	if (!accepted)
		return false;

	// The game's font has ASCII characters only. A lossy conversion turns a
	// letter with an accent into the plain letter.
	NSData *const ascii = [alert.textFields[0].text dataUsingEncoding:NSASCIIStringEncoding allowLossyConversion:YES];
	const size_t length = MIN(ascii.length, size - 1);
	memcpy(text, ascii.bytes, length);
	text[length] = '\0';

	return true;
}
