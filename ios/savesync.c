#include "savesync.h"

#include <string.h>

// The layout of one save slot. A slot starts with a saved game. The rest of
// the slot is an entry in the original game's high-score table. The high
// scores sync between devices, so sync_set_last_levels leaves that entry as it
// is.
enum
{
	GAME_SIZE = 70,
	NAME_OFFSET = 34,  // the saved game's name, padded with spaces
	NAME_SIZE = 14,
};

void sync_set_last_levels(unsigned char *slots, const unsigned char *donor)
{
	static const int last_level_slots[] = { 11, 22 };

	for (size_t i = 0; i < sizeof(last_level_slots) / sizeof(*last_level_slots); ++i)
	{
		const size_t offset = (last_level_slots[i] - 1) * SYNC_SLOT_SIZE;

		if (donor != NULL)
		{
			memcpy(slots + offset, donor + offset, GAME_SIZE);
		}
		else
		{
			// The game treats a slot whose level number is 0 as empty.
			memset(slots + offset, 0, GAME_SIZE);
			memset(slots + offset + NAME_OFFSET, ' ', NAME_SIZE);
		}
	}
}

SyncAction sync_decide(bool have_local, RemoteState remote, bool have_base,
                       bool local_is_remote, bool local_is_base, bool remote_is_base)
{
	switch (remote)
	{
	case REMOTE_NOT_DOWNLOADED:
		// The remote file's contents are unknown, so both files stay as they
		// are until the download finishes.
		return SYNC_NOTHING;

	case REMOTE_ABSENT:
		return have_local ? SYNC_PUSH : SYNC_NOTHING;

	case REMOTE_PRESENT:
		break;
	}

	if (!have_local)
		return SYNC_PULL;
	if (local_is_remote)
		return SYNC_NOTHING;

	if (have_base && local_is_base)
		return SYNC_PULL;
	if (have_base && remote_is_base)
		return SYNC_PUSH;

	// Both files changed, or they never agreed, as when a phone that already
	// has saves finds another phone's file in iCloud Drive.
	return SYNC_CONFLICT;
}
