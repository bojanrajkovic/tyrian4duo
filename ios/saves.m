// Syncs the save file with a copy in the app's iCloud Drive folder.
//
// The game reads and writes the local file, which contains every save slot
// and the high scores. The local file is tyrian.sav in the folder that
// get_user_directory returns, and the remote file is a copy named tyrian.sav
// in the app's iCloud Drive folder. The Files app and a Mac show that folder,
// and iCloud syncs the remote file between devices. savesync.c decides which
// file replaces the other.
//
// The LAST LEVEL saves in the remote file are empty. A LAST LEVEL save is the
// game in progress on one device, and a device that loaded another device's
// LAST LEVEL save would continue the other device's game.
//
// The settings files stay on the device, because a volume or a button layout
// that's right for one phone can be wrong for another.

#import <Foundation/Foundation.h>

#include "config.h"
#include "ios.h"
#include "savesync.h"

static NSString *const save_name = @"tyrian.sav";

// The Documents folder of the app's iCloud Drive folder, or nil when there's
// no iCloud account or iCloud Drive is off for the app.
static NSURL *remote_folder;

// Lists the remote file, downloaded or not, and reports its changes.
static NSMetadataQuery *query;

// When the query first finished listing the folder, or nil before that.
static NSDate *listed_at;

// shortcut: after an install, a restore from a backup, or a sign-in to iCloud,
// the first listing can be empty for a moment before the server's listing
// arrives. The query doesn't report whether a listing came from the server, so
// the app waits this long after each launch's first listing before it treats
// an empty listing as an empty folder. Replace this wait with a server check
// if a sync ever uploads over another phone's file. In that case the
// system keeps the replaced file as a conflict version, and
// keep_conflict_versions saves it as a file of its own.
static const NSTimeInterval EMPTY_LISTING_GRACE = 10;

static NSURL *local_url(void)
{
	return [[NSURL fileURLWithPath:@(get_user_directory()) isDirectory:YES] URLByAppendingPathComponent:save_name];
}

static NSURL *remote_url(void)
{
	return [remote_folder URLByAppendingPathComponent:save_name];
}

// Returns the URL of the base file, which stores the contents that the local
// and remote files had when they last agreed.
static NSURL *base_url(void)
{
#if TARGET_OS_TV
	// tvOS doesn't let an app write to Application Support.
	NSURL *const folder = [NSURL fileURLWithPath:@(get_user_directory()) isDirectory:YES];
#else
	NSURL *const folder = [NSFileManager.defaultManager URLForDirectory:NSApplicationSupportDirectory
	                                                           inDomain:NSUserDomainMask
	                                                  appropriateForURL:nil
	                                                             create:YES
	                                                              error:NULL];
#endif
	return [folder URLByAppendingPathComponent:@"tyrian.sav.synced"];
}

// Reads a file in the iCloud Drive folder through a file coordinator, because
// the system may be writing the file at the same time.
static NSData *read_remote(NSURL *url)
{
	__block NSData *data = nil;
	NSFileCoordinator *const coordinator = [[NSFileCoordinator alloc] initWithFilePresenter:nil];
	[coordinator coordinateReadingItemAtURL:url
	                                options:NSFileCoordinatorReadingWithoutChanges
	                                  error:NULL
	                             byAccessor:^(NSURL *actual) {
		data = [NSData dataWithContentsOfURL:actual];
	}];
	return data;
}

// Writes a file in the iCloud Drive folder. `replaced` is the contents that
// the caller read from the file, or nil if there was no file. If the system
// has changed the file since that read, this function returns false without
// writing, so that the app never overwrites a version that it hasn't read.
static bool write_remote(NSURL *url, NSData *data, NSData *replaced)
{
	__block bool written = false;
	NSFileCoordinator *const coordinator = [[NSFileCoordinator alloc] initWithFilePresenter:nil];
	[coordinator coordinateWritingItemAtURL:url
	                                options:0
	                                  error:NULL
	                             byAccessor:^(NSURL *actual) {
		NSData *const current = [NSData dataWithContentsOfURL:actual];
		if (current == replaced || [current isEqualToData:replaced])
			written = [data writeToURL:actual atomically:YES];
	}];
	return written;
}

// Writes a replaced save file to the iCloud Drive folder under a name that
// includes `date`. The player can rename that file to tyrian.sav to get its
// saves back.
static bool keep_copy(NSData *data, NSDate *date)
{
	NSDateFormatter *const formatter = [[NSDateFormatter alloc] init];
	formatter.locale = [NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
	formatter.dateFormat = @"yyyy-MM-dd HH.mm.ss";

	NSString *const name = [NSString stringWithFormat:@"tyrian (replaced %@).sav", [formatter stringFromDate:date]];
	const bool kept = write_remote([remote_folder URLByAppendingPathComponent:name], data, nil);

	SDL_Log("saves: %s a replaced save file as \"%s\"", kept ? "kept" : "couldn't keep", name.UTF8String);
	return kept;
}

// When two devices upload different files, the system picks one as the remote
// file and stores the others as conflict versions. This function saves each
// conflict version as a file of its own and then marks the conflict as
// resolved.
static void keep_conflict_versions(void)
{
	NSURL *const url = remote_url();
	NSArray<NSFileVersion *> *const versions = [NSFileVersion unresolvedConflictVersionsOfItemAtURL:url];
	if (versions.count == 0)
		return;

	bool all_kept = true;
	for (NSFileVersion *version in versions)
	{
		NSData *const data = read_remote(version.URL);
		if (data != nil && keep_copy(data, version.modificationDate ?: [NSDate date]))
			version.resolved = YES;
		else
			all_kept = false;
	}

	if (all_kept)
		[NSFileVersion removeOtherVersionsOfItemAtURL:url error:NULL];
}

_Static_assert(SYNC_SLOT_COUNT == SAVE_FILES_NUM && SYNC_SLOT_COUNT * SYNC_SLOT_SIZE == SAVE_FILES_SIZE,
               "savesync.h and config.h disagree about the save slots");

// Returns a copy of `file` that has the LAST LEVEL saves of `last_levels`, or
// empty LAST LEVEL saves when `last_levels` is nil. Both arguments are save
// files.
static NSData *with_last_levels(NSData *file, NSData *last_levels)
{
	JE_SaveGameTemp slots, donor;
	JE_decryptSave(file.bytes, slots);
	if (last_levels != nil)
		JE_decryptSave(last_levels.bytes, donor);

	sync_set_last_levels(slots, last_levels != nil ? donor : NULL);
	JE_encryptSave(slots);

	NSMutableData *const copy = [file mutableCopy];
	[copy replaceBytesInRange:NSMakeRange(0, sizeof(slots)) withBytes:slots];
	return copy;
}

static RemoteState remote_state(void)
{
	NSURL *const url = remote_url();

	if ([NSFileManager.defaultManager fileExistsAtPath:url.path])
	{
		NSString *status = nil;
		[url getResourceValue:&status forKey:NSURLUbiquitousItemDownloadingStatusKey error:NULL];
		if ([status isEqualToString:NSURLUbiquitousItemDownloadingStatusCurrent])
			return REMOTE_PRESENT;
	}
	else if (query.resultCount == 0)
	{
		// The query's listing is empty. See EMPTY_LISTING_GRACE.
		const bool settled = listed_at != nil && -listed_at.timeIntervalSinceNow >= EMPTY_LISTING_GRACE;
		return settled ? REMOTE_ABSENT : REMOTE_NOT_DOWNLOADED;
	}

	// The file is listed, but its newest contents aren't on this device yet.
	// Start the download. The query reports when it finishes.
	[NSFileManager.defaultManager startDownloadingUbiquitousItemAtURL:url error:NULL];
	return REMOTE_NOT_DOWNLOADED;
}

// Brings the two files into agreement. Returns true if the local file was
// replaced.
static bool sync_files(void)
{
	if (remote_folder == nil)
		return false;

	keep_conflict_versions();

	NSData *local = [NSData dataWithContentsOfURL:local_url()];
	NSData *const base = [NSData dataWithContentsOfURL:base_url()];

	// A local file that an interrupted write cut short is unreadable, so the
	// sync treats it as missing.
	if (local != nil && (local.length != TYRIAN_SAV_SIZE || !JE_saveFileValid(local.bytes)))
		local = nil;

	const RemoteState state = remote_state();
	NSData *const remote = state == REMOTE_PRESENT ? read_remote(remote_url()) : nil;
	if (state == REMOTE_PRESENT && remote == nil)
	{
		SDL_Log("saves: couldn't read the file in iCloud Drive");
		return false;
	}

	// The game exits when it reads a save file that fails its checksums or
	// whose size isn't TYRIAN_SAV_SIZE, such as a save file from the original
	// Tyrian. Leave such a remote file alone.
	if (remote != nil && (remote.length != TYRIAN_SAV_SIZE || !JE_saveFileValid(remote.bytes)))
	{
		SDL_Log("saves: the file in iCloud Drive isn't a valid Tyrian 2000 save file (%lu bytes)", (unsigned long)remote.length);
		return false;
	}

	// This device uploads and compares `shared`, which is its save file with
	// empty LAST LEVEL saves.
	NSData *const shared = local != nil ? with_last_levels(local, nil) : nil;

	const bool local_is_remote = shared != nil && remote != nil && [shared isEqualToData:remote];
	const SyncAction action = sync_decide(local != nil, state, base != nil,
	                                      local_is_remote,
	                                      shared != nil && base != nil && [shared isEqualToData:base],
	                                      remote != nil && base != nil && [remote isEqualToData:base]);

	switch (action)
	{
	case SYNC_NOTHING:
		if (local_is_remote && ![shared isEqualToData:base])
			[shared writeToURL:base_url() atomically:YES];
		return false;

	case SYNC_PUSH:
		if (write_remote(remote_url(), shared, remote))
		{
			[shared writeToURL:base_url() atomically:YES];
			SDL_Log("saves: copied this device's save file to iCloud Drive");
		}
		else
		{
			SDL_Log("saves: couldn't write the file in iCloud Drive");
		}
		return false;

	case SYNC_CONFLICT:
		// Both files changed. The remote file stays, because other devices
		// may already have it, and the local file is saved beside it under
		// another name.
		if (!keep_copy(local, [NSDate date]))
			return false;
		// fall through
	case SYNC_PULL:
		// This device keeps its own LAST LEVEL saves.
		if (![with_last_levels(remote, local) writeToURL:local_url() atomically:YES])
		{
			SDL_Log("saves: couldn't replace this device's save file");
			return false;
		}
		[remote writeToURL:base_url() atomically:YES];
		SDL_Log("saves: copied the save file from iCloud Drive to this device");
		return true;
	}

	return false;
}

void ios_saves_sync(void)
{
	if (sync_files())
		JE_loadSaveFile();
}

// Gets the app's iCloud Drive folder from the system. Apple's documentation
// says to make this call off the main thread, because the first call can take
// a while. If the call takes longer than 3 seconds, this function returns nil,
// and the saves stay on this device until the next launch.
static NSURL *find_remote_folder(void)
{
	__block NSURL *container = nil;
	dispatch_semaphore_t answered = dispatch_semaphore_create(0);

	dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
		container = [NSFileManager.defaultManager URLForUbiquityContainerIdentifier:nil];
		dispatch_semaphore_signal(answered);
	});

	if (dispatch_semaphore_wait(answered, dispatch_time(DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC)) != 0 || container == nil)
		return nil;

	NSURL *const folder = [container URLByAppendingPathComponent:@"Documents" isDirectory:YES];
	if (![NSFileManager.defaultManager createDirectoryAtURL:folder withIntermediateDirectories:YES attributes:nil error:NULL])
		return nil;
	return folder;
}

void ios_saves_start(void)
{
	remote_folder = find_remote_folder();
	if (remote_folder == nil)
	{
		SDL_Log("saves: iCloud Drive isn't available, so saves stay on this device");
		return;
	}

	// The game loads its saves after this call, so it reads the local file as
	// this sync leaves it.
	sync_files();

	query = [[NSMetadataQuery alloc] init];
	query.searchScopes = @[ NSMetadataQueryUbiquitousDocumentsScope ];
	query.predicate = [NSPredicate predicateWithFormat:@"%K == %@", NSMetadataItemFSNameKey, save_name];

	// The main thread's run loop delivers these notifications while the game
	// reads its events. Each handler calls JE_saveConfiguration, which writes
	// the save file and then syncs. Calling ios_saves_sync alone could replace
	// the save file and lose the high scores and unlocked ships that are only
	// in memory. After the write, a sync that replaces the save file with the
	// remote file first saves the replaced file under another name.
	NSNotificationCenter *const center = NSNotificationCenter.defaultCenter;
	[center addObserverForName:NSMetadataQueryDidFinishGatheringNotification object:query queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note) {
		listed_at = [NSDate date];
		JE_saveConfiguration();

		// Sync again when EMPTY_LISTING_GRACE is over, because the query sends
		// a notification only when the folder changes.
		dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)((EMPTY_LISTING_GRACE + 1) * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
			JE_saveConfiguration();
		});
	}];
	[center addObserverForName:NSMetadataQueryDidUpdateNotification object:query queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note) {
		// The query also reports this app's own uploads, often while a level
		// is running. Only a remote file that differs from the base needs a
		// sync. A background thread compares the two, because reading the
		// remote file on the main thread could delay a picture.
		dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
			NSData *const remote = read_remote(remote_url());
			if (remote != nil && [remote isEqualToData:[NSData dataWithContentsOfURL:base_url()]])
				return;
			dispatch_async(dispatch_get_main_queue(), ^{
				JE_saveConfiguration();
			});
		});
	}];

	[query startQuery];
}
