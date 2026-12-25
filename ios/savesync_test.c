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

enum { SLOTS_SIZE = SYNC_SLOT_COUNT * SYNC_SLOT_SIZE, GAME_SIZE = 70 };

// Returns true if every byte of `slots` outside the saved games of slots 11
// and 22 is `fill`. Those bytes are the other slots and the high-score entries
// at the end of slots 11 and 22.
static bool rest_is(const unsigned char *slots, unsigned char fill)
{
	for (int i = 0; i < SLOTS_SIZE; ++i)
	{
		const int slot = i / SYNC_SLOT_SIZE + 1;
		const bool in_last_level = (slot == 11 || slot == 22) && i % SYNC_SLOT_SIZE < GAME_SIZE;
		if (!in_last_level && slots[i] != fill)
			return false;
	}
	return true;
}

static void last_levels_come_from_the_donor(void)
{
	unsigned char slots[SLOTS_SIZE], donor[SLOTS_SIZE];
	memset(slots, 'a', sizeof(slots));
	memset(donor, 'b', sizeof(donor));

	sync_set_last_levels(slots, donor);

	assert(rest_is(slots, 'a'));
	for (int slot = 11; slot <= 22; slot += 11)
		for (int i = 0; i < GAME_SIZE; ++i)
			assert(slots[(slot - 1) * SYNC_SLOT_SIZE + i] == 'b');
}

static void last_levels_become_empty_without_a_donor(void)
{
	unsigned char slots[SLOTS_SIZE];
	memset(slots, 'a', sizeof(slots));

	sync_set_last_levels(slots, NULL);

	assert(rest_is(slots, 'a'));
	for (int slot = 11; slot <= 22; slot += 11)
	{
		const unsigned char *const game = slots + (slot - 1) * SYNC_SLOT_SIZE;
		assert(game[2] == 0 && game[3] == 0);  // the level number is 0 in an empty slot
		for (int i = 0; i < GAME_SIZE; ++i)
			assert(game[i] == (i >= 34 && i < 48 ? ' ' : 0));  // an empty name is all spaces
	}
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

	last_levels_come_from_the_donor();
	last_levels_become_empty_without_a_donor();

	puts("ok");
	return 0;
}
