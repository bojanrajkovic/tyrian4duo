// Decides how to bring the app's save file and its copy in iCloud Drive into
// agreement. saves.m performs the action that sync_decide returns.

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
	SYNC_PULL,      // replace the local file with the remote one
	SYNC_PUSH,      // replace the remote file with the local one
	SYNC_CONFLICT,  // both changed: keep the local file beside the remote one, then pull
} SyncAction;

// Returns the action that brings the local and remote files into agreement.
// The base is the contents that the two files had when they last agreed. A
// file that still equals the base is unchanged, so the other file replaces it.
// `local_is_remote`, `local_is_base` and `remote_is_base` are true when the
// named pair has equal contents, and false when either file of the pair is
// missing.
SyncAction sync_decide(bool have_local, RemoteState remote, bool have_base,
                       bool local_is_remote, bool local_is_base, bool remote_is_base);

#endif
