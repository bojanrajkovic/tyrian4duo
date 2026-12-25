// Decides how to bring the app's save file and its copy in iCloud Drive into
// agreement. saves.m performs the action that sync_decide returns.
//
// The copy's LAST LEVEL saves are empty. saves.m explains why.

#ifndef SAVESYNC_H
#define SAVESYNC_H

#include <stdbool.h>

// The state of the copy in iCloud Drive.
typedef enum
{
	REMOTE_ABSENT,          // there's no file
	REMOTE_NOT_DOWNLOADED,  // there's a file, but its contents aren't on this device yet
	REMOTE_PRESENT,
} RemoteState;

typedef enum
{
	SYNC_NOTHING,
	SYNC_PULL,      // replace the local file's named saves and high scores with the remote file's
	SYNC_PUSH,      // replace the remote file with a copy of the local file that has empty LAST LEVEL saves
	SYNC_CONFLICT,  // both changed: keep the local file beside the remote one, then pull
} SyncAction;

// Returns the action that brings the local and remote files into agreement.
// The base is the contents that the two files had when they last agreed. A
// file that still equals the base is unchanged, so the other file replaces it.
// `local_is_remote`, `local_is_base` and `remote_is_base` are true when the
// named pair has equal contents, and false when either file of the pair is
// missing. For `local_is_remote` and `local_is_base`, the caller compares the
// local file with its LAST LEVEL saves emptied, because that's the file that a
// device uploads.
SyncAction sync_decide(bool have_local, RemoteState remote, bool have_base,
                       bool local_is_remote, bool local_is_base, bool remote_is_base);

enum
{
	SYNC_SLOT_COUNT = 22,
	SYNC_SLOT_SIZE = 109,  // the size in bytes of one save slot in a decrypted save file
};

// Replaces the LAST LEVEL saves in `slots` with those in `donor`, or with
// empty saves when `donor` is NULL. Each argument points to the decrypted save
// slots of a save file, which are SYNC_SLOT_COUNT * SYNC_SLOT_SIZE bytes long.
// A save file has two LAST LEVEL saves: one for a one-player game and one for
// a two-player game.
void sync_set_last_levels(unsigned char *slots, const unsigned char *donor);

#endif
