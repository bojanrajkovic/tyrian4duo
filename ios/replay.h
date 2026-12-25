// Records a level's input as it's played, and after iOS has ended the app
// during the level, plays the level again from that input up to the moment
// the app stopped.
//
// A level plays out the same way from the same starting state, random seed,
// and input. The engine can't save a level in progress, so the app returns to
// the middle of a level by replaying it. replayfile.h describes the file that
// stores the recording.
//
// While the app replays a level, the engine skips these steps in each tick:
//
//   - showing the tick's picture
//   - waiting for the next tick
//   - playing sound effects
//   - reading input from iOS
//   - drawing the backgrounds
//
// What's left is a small part of a tick's work, so a level replays over a
// thousand times faster than it plays.
//
// The app writes a check value, which is a hash of the level's state, to the
// recording about once for every second of play. If the replayed level's
// state doesn't match a check value, the app ends the level as Quit Level
// does, and the game returns to the shop before that level.

#ifndef IOS_REPLAY_H
#define IOS_REPLAY_H

#include "opentyr.h"
#include "player.h"

#include <stdbool.h>
#include <stdio.h>

// Call at launch when iOS ended the app during a game. If this build of the
// app made a recording, loads the save that the recorded level started from
// and returns true. The next level that the script reader loads is then the
// recorded level.
bool ios_replay_begin(void);

// The script reader calls this before it looks for a section of the script.
// If a replay is beginning, positions the script at the line that loads the
// recorded level, restores the variables that the script had set by that
// line, and returns true.
bool ios_replay_seek_level(FILE *script);

// The script reader calls this when it reads a line that loads a level.
// `line` is where the line starts in the script. Seeds the random number
// generator, so that a replay loads the level with the same random numbers as
// the recording.
void ios_replay_level_line(long line);

// Call when a level's setup is done and its first tick is about to run.
// Starts recording the level, or starts replaying the recording.
void ios_replay_level_started(void);

// Call once a tick, after the tick's input has moved the first player's ship
// from (`from_x`, `from_y`) and set `accel_x`, `accel_y`, and the fire buttons.
// While recording, writes what the input did. While replaying, replaces what
// the input did with what the recorded input did.
void ios_replay_input(Player *ship, int from_x, int from_y, JE_integer *accel_x, JE_integer *accel_y);

// Call at the start of each tick of a level. Returns true if the tick is
// being replayed.
bool ios_replay_begin_tick(void);

// Returns true while a level is being replayed, from the launch to the end of
// the last replayed tick.
bool ios_replay_restoring(void);

// Call when the app goes to the background, because iOS can end the app at
// any time after that. Writes the input recorded so far to the file.
void ios_replay_flush(void);

// Call when a level is over, before its end-of-level screens. Stops recording
// and ends a replay that reached the level's last tick. The recording remains
// until the game writes its next LAST LEVEL save, so that a launch before then
// can return to the end of the level.
void ios_replay_level_over(void);

// Call when a game has ended, and when the game writes its LAST LEVEL save,
// which replaces the save that the recorded level started from. Removes the
// recording.
void ios_replay_discard(void);

#endif // IOS_REPLAY_H
