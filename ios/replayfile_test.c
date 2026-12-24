// Tests replayfile.c. Build and run on any machine, with a file to write:
//   cc -o /tmp/replayfile_test ios/replayfile.c ios/replayfile_test.c && /tmp/replayfile_test /tmp/replay

#include "replayfile.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static const char HEADER[] = "level 3, seed 77";

static const ReplayInput INPUTS[] = {
	{ 0, 0, 0, 0, 0 },
	{ -12, 7, -1, 1, 0x1 },
	{ 216, -150, 300, -300, 0xf },
};

static void write_file(const char *path)
{
	ReplayFile replay;
	assert(replayfile_create(&replay, path, HEADER, sizeof(HEADER)));
	assert(replayfile_write_input(&replay, &INPUTS[0]));
	assert(replayfile_write_check(&replay, 0xdeadbeef));
	assert(replayfile_write_input(&replay, &INPUTS[1]));
	assert(replayfile_write_input(&replay, &INPUTS[2]));
	assert(replayfile_flush(&replay));
	replayfile_close(&replay);
}

static bool same(const ReplayInput *a, const ReplayInput *b)
{
	return a->dx == b->dx && a->dy == b->dy && a->accel_x == b->accel_x && a->accel_y == b->accel_y &&
	       a->buttons == b->buttons;
}

static long file_size(const char *path)
{
	FILE *const file = fopen(path, "rb");
	assert(file != NULL);
	fseek(file, 0, SEEK_END);
	const long size = ftell(file);
	fclose(file);
	return size;
}

int main(int argc, char *argv[])
{
	assert(argc == 2);
	const char *const path = argv[1];

	ReplayFile replay;
	ReplayInput input;
	uint32_t check;
	char header[sizeof(HEADER)];

	// A file reads back as it was written.
	write_file(path);
	assert(replayfile_open(&replay, path, header, sizeof(header)));
	assert(memcmp(header, HEADER, sizeof(HEADER)) == 0);
	assert(replayfile_read(&replay, &input, &check) == REPLAY_INPUT && same(&input, &INPUTS[0]));
	assert(replayfile_read(&replay, &input, &check) == REPLAY_CHECK && check == 0xdeadbeef);
	assert(replayfile_read(&replay, &input, &check) == REPLAY_INPUT && same(&input, &INPUTS[1]));
	assert(replayfile_read(&replay, &input, &check) == REPLAY_INPUT && same(&input, &INPUTS[2]));
	assert(replayfile_read(&replay, &input, &check) == REPLAY_END);
	replayfile_close(&replay);

	const long whole = file_size(path);
	const long last_record = 10;  // an input record's tag and contents

	// A file cut anywhere inside its last record still has the records before
	// it, and a recording continues from them.
	for (long cut = 1; cut <= last_record; ++cut)
	{
		write_file(path);
		assert(truncate(path, whole - cut) == 0);

		assert(replayfile_open(&replay, path, header, sizeof(header)));
		assert(replayfile_read(&replay, &input, &check) == REPLAY_INPUT);
		assert(replayfile_read(&replay, &input, &check) == REPLAY_CHECK);
		assert(replayfile_read(&replay, &input, &check) == REPLAY_INPUT && same(&input, &INPUTS[1]));
		assert(replayfile_read(&replay, &input, &check) == REPLAY_END);

		assert(replayfile_continue(&replay));
		assert(replayfile_write_input(&replay, &INPUTS[0]));
		replayfile_close(&replay);

		assert(file_size(path) == whole);
		assert(replayfile_open(&replay, path, header, sizeof(header)));
		for (int i = 0; i < 3; ++i)
			assert(replayfile_read(&replay, &input, &check) != REPLAY_END);
		assert(replayfile_read(&replay, &input, &check) == REPLAY_INPUT && same(&input, &INPUTS[0]));
		assert(replayfile_read(&replay, &input, &check) == REPLAY_END);
		replayfile_close(&replay);
	}

	// A file with another header size, a cut header, or no file at all doesn't open.
	write_file(path);
	assert(!replayfile_open(&replay, path, header, sizeof(header) - 1));
	assert(replay.file == NULL);
	assert(truncate(path, 12) == 0);
	assert(!replayfile_open(&replay, path, header, sizeof(header)));
	assert(remove(path) == 0);
	assert(!replayfile_open(&replay, path, header, sizeof(header)));

	puts("ok");
	return 0;
}
