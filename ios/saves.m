// Keeps the save file in step with a copy in the app's iCloud Drive folder.
//
// The game reads and writes Documents/tyrian.sav, which holds every save slot
// and the high scores. The copy is tyrian.sav in the app's folder in iCloud
// Drive, which the Files app and a Mac show. The system carries that copy
// between devices. savesync.c decides which file replaces the other.
//
// The settings files stay on the device: a volume or a button layout suits one
// phone.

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

// shortcut: a new install's first listing can be empty for a moment before the
// server's listing arrives, and nothing reports which one a listing is. A
// phone whose save file has never agreed with the remote one waits this long
// after the first listing before it takes an empty folder at its word. Replace
// this with a server check if a first sync ever uploads over another phone's
// file; the system keeps the replaced file as a conflict version, and
// keep_conflict_versions saves it.
static const NSTimeInterval EMPTY_LISTING_GRACE = 10;

static NSURL *local_url(void)
{
	return [[NSURL fileURLWithPath:@(get_user_directory()) isDirectory:YES] URLByAppendingPathComponent:save_name];
}

static NSURL *remote_url(void)
{
	return [remote_folder URLByAppendingPathComponent:save_name];
}

// The contents the local and remote files had when they last agreed.
static NSURL *base_url(void)
{
	NSURL *const folder = [NSFileManager.defaultManager URLForDirectory:NSApplicationSupportDirectory
	                                                           inDomain:NSUserDomainMask
	                                                  appropriateForURL:nil
	                                                             create:YES
	                                                              error:NULL];
	return [folder URLByAppendingPathComponent:@"tyrian.sav.synced"];
}

// Reads a file in the iCloud Drive folder. The system may be writing it.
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

static bool write_remote(NSURL *url, NSData *data)
{
	__block bool written = false;
	NSFileCoordinator *const coordinator = [[NSFileCoordinator alloc] initWithFilePresenter:nil];
	[coordinator coordinateWritingItemAtURL:url
	                                options:NSFileCoordinatorWritingForReplacing
	                                  error:NULL
	                             byAccessor:^(NSURL *actual) {
		written = [data writeToURL:actual atomically:YES];
	}];
	return written;
}

// Saves a replaced save file in the iCloud Drive folder under a name that
// carries a time, so that no save is lost when one file replaces another that
// had changed too. Rename it to tyrian.sav to get its saves back.
static bool keep_copy(NSData *data, NSDate *date)
{
	NSDateFormatter *const formatter = [[NSDateFormatter alloc] init];
	formatter.locale = [NSLocale localeWithLocaleIdentifier:@"en_US_POSIX"];
	formatter.dateFormat = @"yyyy-MM-dd HH.mm.ss";

	NSString *const name = [NSString stringWithFormat:@"tyrian (replaced %@).sav", [formatter stringFromDate:date]];
	const bool kept = write_remote([remote_folder URLByAppendingPathComponent:name], data);

	SDL_Log("saves: %s a replaced save file as \"%s\"", kept ? "kept" : "couldn't keep", name.UTF8String);
	return kept;
}

// When two devices upload different files, the system picks one as the remote
// file and holds the others as conflict versions. Keeps each of those as a
// file of its own, then tells the system that the conflict is settled.
static void keep_conflict_versions(void)
{
	NSURL *const url = remote_url();
	NSArray<NSFileVersion *> *const versions = [NSFileVersion unresolvedConflictVersionsOfItemAtURL:url];
	if (versions.count == 0)
		return;

	bool all_kept = true;
	for (NSFileVersion *version in versions)
	{
		NSData *const data = [NSData dataWithContentsOfURL:version.URL];
		if (data != nil && keep_copy(data, version.modificationDate ?: [NSDate date]))
			version.resolved = YES;
		else
			all_kept = false;
	}

	if (all_kept)
		[NSFileVersion removeOtherVersionsOfItemAtURL:url error:NULL];
}

static RemoteState remote_state(bool have_base)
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
		// The folder's listing has no such file. See EMPTY_LISTING_GRACE.
		const bool settled = listed_at != nil && (have_base || -listed_at.timeIntervalSinceNow >= EMPTY_LISTING_GRACE);
		return settled ? REMOTE_ABSENT : REMOTE_NOT_DOWNLOADED;
	}

	// The file is listed, but its newest contents aren't here. The query
	// reports when they are.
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

	NSData *const local = [NSData dataWithContentsOfURL:local_url()];
	NSData *const base = [NSData dataWithContentsOfURL:base_url()];

	const RemoteState state = remote_state(base != nil);
	NSData *const remote = state == REMOTE_PRESENT ? read_remote(remote_url()) : nil;
	if (state == REMOTE_PRESENT && remote == nil)
	{
		SDL_Log("saves: couldn't read the file in iCloud Drive");
		return false;
	}

	// The game ends when it reads a save file of another size, such as one
	// from the original Tyrian. Leave such a file alone.
	if (remote != nil && remote.length != TYRIAN_SAV_SIZE)
	{
		SDL_Log("saves: the file in iCloud Drive isn't a Tyrian 2000 save file (%lu bytes)", (unsigned long)remote.length);
		return false;
	}

	const bool local_is_remote = local != nil && remote != nil && [local isEqualToData:remote];
	const SyncAction action = sync_decide(local != nil, state, base != nil,
	                                      local_is_remote,
	                                      local != nil && base != nil && [local isEqualToData:base],
	                                      remote != nil && base != nil && [remote isEqualToData:base]);

	switch (action)
	{
	case SYNC_NOTHING:
		if (local_is_remote && ![local isEqualToData:base])
			[local writeToURL:base_url() atomically:YES];
		return false;

	case SYNC_PUSH:
		if (write_remote(remote_url(), local))
		{
			[local writeToURL:base_url() atomically:YES];
			SDL_Log("saves: copied this device's save file to iCloud Drive");
		}
		else
		{
			SDL_Log("saves: couldn't write the file in iCloud Drive");
		}
		return false;

	case SYNC_CONFLICT:
		// Both files changed. The one in iCloud Drive stays, because other
		// devices may already have it. This device's file goes beside it.
		if (!keep_copy(local, [NSDate date]))
			return false;
		// fall through
	case SYNC_PULL:
		if (![remote writeToURL:local_url() atomically:YES])
		{
			SDL_Log("saves: couldn't replace this device's save file");
			return false;
		}
		[remote writeToURL:base_url() atomically:YES];
		SDL_Log("saves: took the save file from iCloud Drive");
		return true;
	}

	return false;
}

void ios_saves_sync(void)
{
	if (sync_files())
		JE_loadSaveFile();
}

// Asks the system for the iCloud Drive folder. The system says to ask on
// another thread, because the first answer can take a while. Without an
// answer in time, the saves stay on this device until the next launch.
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

	// The game hasn't loaded its saves yet, so it reads whatever this leaves
	// in the local file.
	sync_files();

	query = [[NSMetadataQuery alloc] init];
	query.searchScopes = @[ NSMetadataQueryUbiquitousDocumentsScope ];
	query.predicate = [NSPredicate predicateWithFormat:@"%K == %@", NSMetadataItemFSNameKey, save_name];

	// The main thread's run loop delivers these while the game reads its events.
	NSNotificationCenter *const center = NSNotificationCenter.defaultCenter;
	[center addObserverForName:NSMetadataQueryDidFinishGatheringNotification object:query queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note) {
		listed_at = [NSDate date];
		ios_saves_sync();

		// A phone that waits out EMPTY_LISTING_GRACE gets no other event to
		// act on once the wait is over.
		dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)((EMPTY_LISTING_GRACE + 1) * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
			ios_saves_sync();
		});
	}];
	[center addObserverForName:NSMetadataQueryDidUpdateNotification object:query queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *note) {
		ios_saves_sync();
	}];

	[query startQuery];
}
