# Tyrian 2000 for iPhone

This is a fork of [OpenTyrian2000](https://github.com/KScl/opentyrian2000), the
open-source engine for the DOS shooter Tyrian 2000. It adds an iOS app that
lets you play the whole game by touch. The levels, the shop, the story, and the
data files are the original game's. The fork changes the controls and the way
the app draws each frame.

I built it for the iPhone Duo, which folds. The app runs in landscape, on both
the narrow outer screen and the nearly square inner screen. It also runs on
other iPhones, and it builds for iPad, though I haven't tested it there.

The game data isn't in this repository. Tyrian 2000 is freeware. The plain-text
[README](README) says where to get the data and how to build the app.

## Playing by touch

- **Drag anywhere to steer.** The ship moves the same distance as your finger,
  so you can drag from anywhere and keep your finger off the ship. The main
  weapons fire while your finger is down.
- **Buttons show what they fire.** LEFT shows the left sidekick's icon and
  RIGHT shows the right sidekick's. MODE shows the rear weapon, and SPECIAL
  shows the special weapon. The special weapon's picture is dim while the
  weapon recharges. A button appears only while it does something. LEFT and
  RIGHT, for example, each appear only when the ship has a sidekick on that
  side. When a sidekick has limited ammo, its button also shows how much is
  left.
- **Shield and armor on the ship.** The ship's outline is blue while the ship
  has shield, and brighter with more shield. Once the shield is gone, the
  outline shows the armor, from yellow at full armor down to dark red.
- **Generator power under the ship.** A small bar under the ship shows how
  much power the generator has left, so you can watch it while you fire.
- **A larger playfield.** On an iPhone, the app shows only the playfield
  during a level, without the status panel beside it or the message bar under
  it. The ship and the buttons show what the panel shows, and the game's
  messages appear under the cash.
- **Lives beside the cash.** In a one-player arcade game, a small ship appears
  to the right of the cash for each extra life.
- **Weapons off.** The FIRE button turns the main weapons off and on. With
  them off, you can keep dodging while the generator recharges the shield.
- **Steer with a stick.** A setting replaces the drag with a stick that
  appears under your thumb. You then hold FIRE to shoot, and the other buttons
  are in a band along two sides of the FIRE button.
- **Either thumb.** A setting puts the buttons on the left or the right.
- **Haptics.** An iPhone plays a haptic when the ship picks something up,
  takes a hit to its armor, or is lost. A setting turns haptics off.
- **Game controllers.** An Xbox, PlayStation, Switch Pro, or MFi (Made for
  iPhone) controller works in the menus and in a level as soon as it connects.
  The bottom face button or the right trigger fires. A level hides its touch
  buttons while a controller is connected.
- **Apple TV.** The app also builds for tvOS, where you play it with a
  controller or the Siri Remote. The remote's touch surface steers the ship
  like a trackpad, and its buttons work the menus. A Picture setting
  smooths the pixels' edges with the hq4x scaler, for when you sit close to
  the TV.
- **Folded or unfolded.** The app stays in landscape. On the outer screen the
  buttons are in a column beside the picture. On the inner screen the picture
  fills the width, and the buttons cover the edge of the playfield.
- **Two taps in the shop.** The first tap selects an item, as hovering the
  mouse does on a desktop, and the second tap confirms it.
- **Hidden game modes still work.** Touch and hold the title screen to open a
  popup, then type one of the original game's codes.
- **Destruct by touch.** The code `DESTRUCT` opens an artillery minigame
  against the computer. Drag anywhere to move the crosshair, lift to fire, and
  tap to fire again with the same aim. Tap a vehicle to switch to it. The
  helicopter follows your finger, and a tap with a second finger drops a bomb.
  When no finger is flying the helicopter, a one-finger tap drops a bomb. The
  jumper jumps when you swipe up.
- **You type names in a system popup.** The game opens the popup when you save
  a game or enter a high score.

The plain-text [README](README) lists every control.

## Smooth motion

The original game runs its logic about 35 times a second and draws one frame
each time. Each of those steps is a tick. On a 120 Hz display, 35 frames a
second looks choppy.

The app keeps the game's timing and adds frames between its ticks. On each
tick, the app records what the game drew: every sprite, background layer, and
star. On every display refresh, the app draws each of them again, at a point
between its positions on the last two ticks. A level runs at 119.8 frames a
second on the iPhone Duo.

In a level, the app draws these frames at four times the game's resolution and
places each drawing to the nearest quarter of a game pixel. On whole pixels, a
background that scrolls one pixel a tick would stand still for three or four
frames and then jump. The jump is visible on finely patterned ground.

| What you see | How it moves at 120 Hz |
| --- | --- |
| Backgrounds, enemies, shots, stars | Drawn between their last two tick positions |
| Your ship | Drawn where your finger is now, ahead of the game's own position |
| The shop's weapon preview | Drawn between its last two tick positions, as in a level |

The app draws the ship differently. The game's own position for the ship trails
the finger, because one tick reads the finger's position and the next tick
shows the result. On every frame, the app draws the ship where the finger is.
The game still uses its own position for shots and hits, which is within about
a twentieth of a second of the finger. Ticks also read the finger's position at
times exactly one tick apart, so a steady drag moves the ship in equal steps.

## Keeping your place

Without warning, iOS can end an app that's in the background. The app has two
ways to put you back where you were, and it syncs your saves between devices.

```mermaid
flowchart TD
    A[Launch] --> B{Was a game in progress?}
    B -- no --> T[Title screen]
    B -- yes --> C{Is there a recording of the level?}
    C -- no --> S[Open the last shop, with the ship and cash you had there]
    C -- yes --> R[Replay the level's recorded input without showing it]
    R --> M{Does the game's state match the recording?}
    M -- yes --> P[Show the level, paused, at the moment you left]
    M -- no --> S
```

- **Mid-level.** During a level the app records each tick's input. A level
  plays out identically from the same input, so on the next launch the app
  replays the recording with drawing, sound, and delays switched off. A level
  of 9,000 ticks, more than four minutes of play, replays in about a tenth of
  a second in the simulator. Every 32 ticks the app also writes a check value,
  computed from the game's state, to the recording. If the replayed state
  doesn't match a check value, the app opens the last shop.
- **In the shop.** The app saves the game when a shop opens. If there's no
  recording to replay, the next launch opens that shop.
- **Across devices.** With iCloud Drive on, named saves (the ones you make in
  a numbered slot) and high scores sync between devices, and the save file
  appears in the Files app. The game in progress stays on its own device, so
  one device never continues another device's level.

A level also pauses when a call or a notification interrupts the app. When you
tap, the game counts down from 3 and then resumes the level.

## What's different from upstream

The story mode is intact. The iOS app leaves out these parts of the desktop
game, because a touch-screen phone makes them unnecessary:

- The software scalers and the Graphics menu. The renderer scales the picture
  to the window, at the resolution of whichever screen is on.
- The detail setting. The app always plays at the highest detail.
- Game speeds above Normal.
- The two-player and network modes, and the joystick, keyboard, and mouse
  settings.

Two changes also apply to desktop builds. With mouse steering, the ship
responds to slow mouse movement. A paused game stays paused until its window
has focus again.

## Working on it

The iOS code is in `ios/`, and the engine changes are in `src/`.

- `ios/build-sdl.sh` builds SDL2 as a static library, and XcodeGen generates
  the Xcode project from `ios/project.yml`. The project has an iOS app and a
  tvOS app that share their sources.
- Set the environment variable `TYRIAN_START` to an episode and section, such
  as `1,3`, to start the game at that level. `doc/levels.txt` lists every
  level of every episode.
- With the environment variable `TYRIAN_INTERP_CHECK` set, the app prints the
  tick and frame rates and checks each tick's recorded drawings against the
  frame that the game drew.
- These tests run on any machine:
  - `ios/finger_test.c` tests the finger timing.
  - `ios/aim_test.c` tests the aiming in Destruct.
  - `ios/replayfile_test.c` tests the recording's file format.
  - `ios/savesync_test.c` tests the save sync.
- `ios/outline_test.c` tests the ship's outline and runs on a Mac.
- `ios/upload.sh` uploads a build to App Store Connect for TestFlight.

## How this was built

*Editor's Note: This is hand-written.*

I just got an iPhone Duo because my 17 Pro Max's screen broke, and I've found
myself surprisingly loving the device. I wanted to do something fun and visual
and not at all care about the architecture, and then I thought of the Christmas
mode in Tyrian 2000, and thought to myself: "Hell yes, I want to play that game
on my new phone." I fired up Claude Code, pointed it at OpenTyrian and
OpenTyrian2000 and started asking for features, QoL improvements, chasing
performance, etc. I played levels on the Duo and complained, and Claude read
the engine, changed it, and asked me to play again.

At this point, this game feels really good played on my Duo: it holds a steady
120 FPS (we optimized stuff that ran slow before even, like background
starfields) basically everywhere, it has QoL niceties like save sharing &
restore-on-background (exactly as stupidly as you think: recording and
replaying every input of every level[^1], plugged into the network code that
powers multiplayer).

Issues and pull requests are welcome.

[^1]: The game logic of a 1995 shooter runs about 2,700 times faster than real
    time on current hardware. We can replay 4.3 minutes of game ticks in 94
    milliseconds in the simulator.

## License and credits

The engine code comes from
[OpenTyrian](https://github.com/opentyrian/opentyrian) and
[OpenTyrian2000](https://github.com/KScl/opentyrian2000), which are licensed
under the GNU General Public License, version 2 (see [COPYING](COPYING)).
Eclipse Software made Tyrian and Tyrian 2000, and the games are now freeware.
The app links [SDL2](https://github.com/libsdl-org/SDL).

This fork isn't on the App Store.
