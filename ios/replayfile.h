// Reads and writes the file that records a level's input, so that the level
// can be played again to the same moment. The file is a header, whose contents
// are the caller's, and then one record for each input and each check value,
// in the order they were written.
//
// A file that was cut short holds an earlier moment of the same level: the
// reader returns its whole records and then REPLAY_END.

#ifndef REPLAYFILE_H
#define REPLAYFILE_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

// What one tick's input did to a ship.
typedef struct
{
	int16_t dx, dy;            // how far the ship moved
	int16_t accel_x, accel_y;  // the push that the move gives the ship's shots and sidekicks
	uint8_t buttons;           // bit n is set when fire button n is down
} ReplayInput;

typedef enum
{
	REPLAY_END,  // there are no more whole records
	REPLAY_INPUT,
	REPLAY_CHECK,
} ReplayKind;

typedef struct
{
	FILE *file;      // NULL when the file isn't open
	long whole_end;  // where the last whole record that was read ends
} ReplayFile;

// Creates the file, replacing one that's there, and writes the header.
// Returns false if the file can't be created or written.
bool replayfile_create(ReplayFile *replay, const char *path, const void *header, uint32_t header_size);

// Opens the file and reads its header. Returns false, with the file closed,
// if there's no file or it doesn't start with a whole header of this size.
bool replayfile_open(ReplayFile *replay, const char *path, void *header, uint32_t header_size);

// Reads the next record into `input` or `check`, according to the kind
// returned.
ReplayKind replayfile_read(ReplayFile *replay, ReplayInput *input, uint32_t *check);

// Call after replayfile_read returns REPLAY_END. Removes whatever follows the
// last whole record, so that later writes continue the recording. Returns
// false if the file can't be changed.
bool replayfile_continue(ReplayFile *replay);

// These return false if the record can't be written. The file then lacks a
// record, so the caller must stop recording and remove the file.
bool replayfile_write_input(ReplayFile *replay, const ReplayInput *input);
bool replayfile_write_check(ReplayFile *replay, uint32_t check);

// Hands the records written so far to the system. Returns false if they can't
// be written.
bool replayfile_flush(ReplayFile *replay);

void replayfile_close(ReplayFile *replay);

#endif // REPLAYFILE_H
