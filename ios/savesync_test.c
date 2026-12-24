// Tests savesync.c. Build and run on any machine:
//   cc -o /tmp/savesync_test ios/savesync.c ios/savesync_test.c && /tmp/savesync_test

#include "savesync.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

// Each file's contents are a string, and NULL is a missing file.
static SyncAction decide(const char *local, RemoteState state, const char *remote, const char *base)
{
	const bool have_remote = state == REMOTE_PRESENT;
	return sync_decide(local != NULL, state, base != NULL,
	                   local != NULL && have_remote && strcmp(local, remote) == 0,
	                   local != NULL && base != NULL && strcmp(local, base) == 0,
	                   have_remote && base != NULL && strcmp(remote, base) == 0);
}

int main(void)
{
	// The first phone finds nothing in iCloud Drive.
	assert(decide("a", REMOTE_ABSENT, NULL, NULL) == SYNC_PUSH);
	assert(decide(NULL, REMOTE_ABSENT, NULL, NULL) == SYNC_NOTHING);

	// A new phone with no saves takes the file from iCloud Drive.
	assert(decide(NULL, REMOTE_PRESENT, "a", NULL) == SYNC_PULL);

	// The files agree.
	assert(decide("a", REMOTE_PRESENT, "a", "a") == SYNC_NOTHING);
	assert(decide("a", REMOTE_PRESENT, "a", NULL) == SYNC_NOTHING);

	// One file changed since they agreed.
	assert(decide("b", REMOTE_PRESENT, "a", "a") == SYNC_PUSH);
	assert(decide("a", REMOTE_PRESENT, "b", "a") == SYNC_PULL);

	// Both changed, or they never agreed.
	assert(decide("b", REMOTE_PRESENT, "c", "a") == SYNC_CONFLICT);
	assert(decide("b", REMOTE_PRESENT, "c", NULL) == SYNC_CONFLICT);

	// While the remote file's contents haven't arrived, both files stay as
	// they are, whatever the local file contains.
	assert(decide("b", REMOTE_NOT_DOWNLOADED, NULL, "a") == SYNC_NOTHING);
	assert(decide("a", REMOTE_NOT_DOWNLOADED, NULL, NULL) == SYNC_NOTHING);
	assert(decide(NULL, REMOTE_NOT_DOWNLOADED, NULL, NULL) == SYNC_NOTHING);

	// The remote file was deleted, so the local file replaces it.
	assert(decide("a", REMOTE_ABSENT, NULL, "a") == SYNC_PUSH);

	puts("ok");
	return 0;
}
