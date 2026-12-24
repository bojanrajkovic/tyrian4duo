#include "replayfile.h"

#include <string.h>
#include <unistd.h>

static const char MAGIC[4] = { 'T', 'Y', 'R', 'P' };

enum
{
	INPUT_TAG = 'i',
	INPUT_SIZE = 9,
	CHECK_TAG = 'c',
	CHECK_SIZE = 4,
};

static void put16(uint8_t *bytes, int16_t value)
{
	bytes[0] = (uint16_t)value & 0xff;
	bytes[1] = (uint16_t)value >> 8;
}

static int16_t get16(const uint8_t *bytes)
{
	return (int16_t)(bytes[0] | bytes[1] << 8);
}

static void put32(uint8_t *bytes, uint32_t value)
{
	for (int i = 0; i < 4; ++i)
		bytes[i] = value >> (8 * i) & 0xff;
}

static uint32_t get32(const uint8_t *bytes)
{
	return bytes[0] | bytes[1] << 8 | bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}

bool replayfile_create(ReplayFile *replay, const char *path, const void *header, uint32_t header_size)
{
	uint8_t size[4];
	put32(size, header_size);

	replay->file = fopen(path, "w+b");
	if (replay->file == NULL)
		return false;

	if (fwrite(MAGIC, sizeof(MAGIC), 1, replay->file) != 1 ||
	    fwrite(size, sizeof(size), 1, replay->file) != 1 ||
	    fwrite(header, header_size, 1, replay->file) != 1)
	{
		replayfile_close(replay);
		return false;
	}

	replay->whole_end = ftell(replay->file);
	return true;
}

bool replayfile_open(ReplayFile *replay, const char *path, void *header, uint32_t header_size)
{
	char magic[sizeof(MAGIC)];
	uint8_t size[4];

	replay->file = fopen(path, "r+b");
	if (replay->file == NULL)
		return false;

	if (fread(magic, sizeof(magic), 1, replay->file) != 1 || memcmp(magic, MAGIC, sizeof(MAGIC)) != 0 ||
	    fread(size, sizeof(size), 1, replay->file) != 1 || get32(size) != header_size ||
	    fread(header, header_size, 1, replay->file) != 1)
	{
		replayfile_close(replay);
		return false;
	}

	replay->whole_end = ftell(replay->file);
	return true;
}

ReplayKind replayfile_read(ReplayFile *replay, ReplayInput *input, uint32_t *check)
{
	uint8_t bytes[INPUT_SIZE];

	const int tag = fgetc(replay->file);

	if (tag == INPUT_TAG && fread(bytes, INPUT_SIZE, 1, replay->file) == 1)
	{
		input->dx = get16(bytes);
		input->dy = get16(bytes + 2);
		input->accel_x = get16(bytes + 4);
		input->accel_y = get16(bytes + 6);
		input->buttons = bytes[8];

		replay->whole_end = ftell(replay->file);
		return REPLAY_INPUT;
	}

	if (tag == CHECK_TAG && fread(bytes, CHECK_SIZE, 1, replay->file) == 1)
	{
		*check = get32(bytes);

		replay->whole_end = ftell(replay->file);
		return REPLAY_CHECK;
	}

	return REPLAY_END;
}

bool replayfile_continue(ReplayFile *replay)
{
	return fflush(replay->file) == 0 &&
	       ftruncate(fileno(replay->file), replay->whole_end) == 0 &&
	       fseek(replay->file, replay->whole_end, SEEK_SET) == 0;
}

bool replayfile_write_input(ReplayFile *replay, const ReplayInput *input)
{
	uint8_t bytes[1 + INPUT_SIZE] = { INPUT_TAG };
	put16(bytes + 1, input->dx);
	put16(bytes + 3, input->dy);
	put16(bytes + 5, input->accel_x);
	put16(bytes + 7, input->accel_y);
	bytes[9] = input->buttons;

	return fwrite(bytes, sizeof(bytes), 1, replay->file) == 1;
}

bool replayfile_write_check(ReplayFile *replay, uint32_t check)
{
	uint8_t bytes[1 + CHECK_SIZE] = { CHECK_TAG };
	put32(bytes + 1, check);

	return fwrite(bytes, sizeof(bytes), 1, replay->file) == 1;
}

bool replayfile_flush(ReplayFile *replay)
{
	return fflush(replay->file) == 0;
}

void replayfile_close(ReplayFile *replay)
{
	if (replay->file != NULL)
		fclose(replay->file);
	replay->file = NULL;
}
