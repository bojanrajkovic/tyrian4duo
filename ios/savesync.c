#include "savesync.h"

SyncAction sync_decide(bool have_local, RemoteState remote, bool have_base,
                       bool local_is_remote, bool local_is_base, bool remote_is_base)
{
	switch (remote)
	{
	case REMOTE_NOT_DOWNLOADED:
		// Its contents are unknown, so nothing may replace it yet.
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

	// Both changed, or they never agreed: a phone that already had saves
	// finds another phone's file in iCloud Drive.
	return SYNC_CONFLICT;
}
