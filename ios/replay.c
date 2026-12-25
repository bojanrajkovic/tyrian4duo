#include "replay.h"

#include "replayfile.h"

#include "config.h"
#include "mainint.h"
#include "mtrand.h"
#include "shots.h"
#include "tyrian2.h"
#include "varz.h"

#include "SDL.h"

#include <mach-o/dyld.h>
#include <mach-o/loader.h>

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

// The number of inputs between check values. The app writes a check value
// about once a second.
enum { CHECK_EVERY = 32 };

// What a replay needs to start the level in the same state as the recorded
// level.
typedef struct
{
	// The linker's identifier for the program. A recording plays the same
	// way only in the build that made it.
	uint8_t build[16];

	uint32_t seed;
	int32_t level_line;  // where the level's line starts in the episode's script

	// The LAST LEVEL save that the game wrote when the level started.
	JE_SaveFileType save;

	// Variables that the script had set by the level's line. A fresh launch
	// starts with their defaults.
	uint8_t section;
	uint8_t save_level;
	uint8_t extra_game;
	uint8_t use_last_bank;

	// Both ships at the start of the level's first tick. Level setup resets
	// only part of a ship's state. The rear weapon's mode and the sidekicks'
	// positions, for example, still have their values from the previous level.
	Player players[2];

	// The difficulty before the level's setup. In the last episode the setup
	// lowers the difficulty, and the save stores the lowered value.
	JE_shortint difficulty;
} Header;

static enum { IDLE, RECORDING, RESTORING } state;

static ReplayFile file;
static Header header;  // the header of the recording being replayed

static uint32_t seed;
static long level_line;
static bool seek_pending;    // a replay has begun and the script reader hasn't loaded its level yet
static unsigned int inputs;  // the number of inputs since the level started

// The record that follows the last input that the replay applied.
static ReplayInput next_input;

static Uint32 restore_started;

// True from the start of a replay to the end of the tick that applies the
// recording's last input. While it's true, the engine runs ticks without
// showing them.
static bool unseen;

// After a replay, the number of ticks until the app requests a pause.
static int pause_in;

static const char *path(void)
{
	static char path[1024];
	if (path[0] == '\0')
	{
#ifdef __TVOS__
		// tvOS doesn't let an app write to Application Support.
		strlcpy(path, get_user_directory(), sizeof(path));
#else
		// The app's private folder. iOS creates Library but not this folder.
		snprintf(path, sizeof(path), "%s/Library/Application Support", getenv("HOME"));
		mkdir(path, 0700);
#endif
		strlcat(path, "/level-replay", sizeof(path));
	}
	return path;
}

static void build_id(uint8_t id[16])
{
	memset(id, 0, 16);

	const struct mach_header_64 *const program = (const struct mach_header_64 *)_dyld_get_image_header(0);
	const struct load_command *command = (const struct load_command *)(program + 1);
	for (uint32_t i = 0; i < program->ncmds; ++i)
	{
		if (command->cmd == LC_UUID)
			memcpy(id, ((const struct uuid_command *)command)->uuid, 16);
		command = (const struct load_command *)((const char *)command + command->cmdsize);
	}
}

static uint32_t mix(uint32_t hash, uint32_t value)
{
	return (hash ^ value) * 16777619u;
}

// Returns a hash of the random number generator's position, the first ship,
// the enemies, and the shots. Almost any difference in a level soon changes
// how many random numbers a tick generates, so the hash also changes when
// state outside this list differs.
static uint32_t check_value(void)
{
	uint32_t hash = 2166136261u;
	hash = mix(hash, (uint32_t)mt_position());
	hash = mix(hash, curLoc);
	hash = mix(hash, (uint32_t)player[0].x);
	hash = mix(hash, (uint32_t)player[0].y);
	hash = mix(hash, player[0].armor);
	hash = mix(hash, player[0].shield);
	hash = mix(hash, (uint32_t)player[0].cash);
	hash = mix(hash, player[0].weapon_mode);
	hash = mix(hash, player[0].items.weapon[FRONT_WEAPON].power);
	hash = mix(hash, player[0].items.weapon[REAR_WEAPON].power);
	hash = mix(hash, enemyKilled);
	hash = mix(hash, totalEnemy);

	for (unsigned int i = 0; i < COUNTOF(enemy); ++i)
	{
		hash = mix(hash, enemyAvail[i]);
		if (enemyAvail[i] != 1)
		{
			hash = mix(hash, (uint32_t)enemy[i].ex);
			hash = mix(hash, (uint32_t)enemy[i].ey);
			hash = mix(hash, enemy[i].armorleft);
			hash = mix(hash, enemy[i].enemycycle);
		}
	}

	for (unsigned int i = 0; i < COUNTOF(shotAvail); ++i)
	{
		hash = mix(hash, shotAvail[i]);
		if (shotAvail[i] != 0)
		{
			hash = mix(hash, (uint32_t)playerShotData[i].shotX);
			hash = mix(hash, (uint32_t)playerShotData[i].shotY);
		}
	}

	for (unsigned int i = 0; i < COUNTOF(enemyShot); ++i)
	{
		hash = mix(hash, enemyShotAvail[i]);
		if (!enemyShotAvail[i])
		{
			hash = mix(hash, (uint32_t)enemyShot[i].sx);
			hash = mix(hash, (uint32_t)enemyShot[i].sy);
		}
	}

	for (unsigned int i = 0; i < COUNTOF(player[0].sidekick); ++i)
	{
		hash = mix(hash, (uint32_t)player[0].sidekick[i].x);
		hash = mix(hash, (uint32_t)player[0].sidekick[i].y);
		hash = mix(hash, (uint32_t)player[0].sidekick[i].ammo);
	}

	hash = mix(hash, player[0].superbombs);
	hash = mix(hash, player[0].is_alive);
	hash = mix(hash, player[0].invulnerable_ticks);
	return hash;
}

static void stop_recording(void)
{
	replayfile_close(&file);
	remove(path());
	state = IDLE;
}

// Removes the recording and ends the level. advance calls this when the
// replayed level's state doesn't match a check value.
static void fail(void)
{
	printf("replay: state doesn't match the recording after %u inputs, returning to the shop before the level\n", inputs);

	stop_recording();

	ingamemenu_pressed = false;
	pause_pressed = false;

	// Sets the flags that Quit Level sets. The game then loads the LAST LEVEL
	// save and runs the script from the save's section.
	reallyEndLevel = true;
	playerEndLevel = true;
}

// Call after the replay applies the recording's last input. Switches to
// recording, so that the app appends the rest of the level's input to the
// same file.
static void finish(void)
{
	printf("replay: replayed %u inputs in %u ms\n", inputs, SDL_GetTicks() - restore_started);

	if (replayfile_continue(&file))
		state = RECORDING;
	else
		stop_recording();

	// The title screen removed the mark when this launch began. The app
	// writes the mark again only now, so that if the app ends during a replay,
	// the next launch opens the title screen instead of replaying the level
	// again.
	mark_game_in_progress();

	// Discards pause and menu presses made during the replay, because the
	// player couldn't see the level. Then requests a pause, so that the player
	// first sees the level paused. A test with TYRIAN_REPLAY_STOP set runs
	// unattended, so it skips the pause.
	ingamemenu_pressed = false;
	pause_pressed = false;
	pause_in = SDL_getenv("TYRIAN_REPLAY_STOP") == NULL ? 2 : 0;
}

// Reads the record after the input that the replay just applied.
static void advance(void)
{
	uint32_t check;
	ReplayKind kind = replayfile_read(&file, &next_input, &check);

	if (kind == REPLAY_CHECK)
	{
		if (check != check_value())
		{
			fail();
			return;
		}

		kind = replayfile_read(&file, &next_input, &check);
	}

	if (kind != REPLAY_INPUT)
		finish();
}

bool ios_replay_begin(void)
{
	uint8_t build[16];
	build_id(build);

	if (!replayfile_open(&file, path(), &header, sizeof(header)))
	{
		remove(path());
		return false;
	}
	if (memcmp(header.build, build, sizeof(build)) != 0)
	{
		printf("replay: another build of the app made the recording\n");
		stop_recording();
		return false;
	}

	saveFiles[11 - 1] = header.save;
	JE_loadGame(11);
	mainLevel = header.section;
	difficultyLevel = header.difficulty;

	state = RESTORING;
	unseen = true;
	seek_pending = true;
	restore_started = SDL_GetTicks();
	return true;
}

bool ios_replay_seek_level(FILE *script)
{
	if (!seek_pending)
		return false;
	seek_pending = false;

	fseek(script, header.level_line, SEEK_SET);

	saveLevel = header.save_level;
	extraGame = header.extra_game;
	useLastBank = header.use_last_bank;
	return true;
}

void ios_replay_level_line(long line)
{
	level_line = line;

	// A recorded level uses a new seed, so its random numbers differ from
	// play to play, as they would if the generator had run since launch. A
	// replayed level uses the recording's seed.
	seed = state == RESTORING ? header.seed : (uint32_t)time(NULL) * 2654435761u ^ (uint32_t)mt_rand();
	mt_srand(seed);
}

void ios_replay_level_started(void)
{
	// The setup between the level's line and here shows pictures for varying
	// lengths of time, so the number of random numbers that it generates can
	// vary too. Seeding again here starts the recording and the replay from
	// the same generator state.
	mt_srand(seed + 1);

	inputs = 0;

	if (state == RESTORING)
	{
		for (unsigned int i = 0; i < COUNTOF(player); ++i)
		{
			Uint8 *const lives = player[i].lives;  // points into this run's memory
			player[i] = header.players[i];
			player[i].lives = lives;
		}

		advance();
		return;
	}

	// Records only levels that have one ship and write a LAST LEVEL save. A
	// galaga level adds a second ship with its own input.
	if (play_demo || doNotSaveBackup || timedBattleMode || twoPlayerMode || galagaMode)
		return;

	Header started = {
		.seed = seed,
		.level_line = (int32_t)level_line,
		.save = saveFiles[11 - 1],
		.section = mainLevel,
		.save_level = saveLevel,
		.extra_game = extraGame,
		.use_last_bank = useLastBank,
		.players = { player[0], player[1] },
		.difficulty = oldDifficultyLevel,  // the level's setup keeps it here
	};
	build_id(started.build);

	if (replayfile_create(&file, path(), &started, sizeof(started)))
		state = RECORDING;
	else
		printf("replay: can't create %s\n", path());
}

void ios_replay_input(Player *ship, int from_x, int from_y, JE_integer *accel_x, JE_integer *accel_y)
{
	if (state == RESTORING)
	{
		ship->x = from_x + next_input.dx;
		ship->y = from_y + next_input.dy;
		*accel_x = next_input.accel_x;
		*accel_y = next_input.accel_y;
		for (unsigned int i = 0; i < COUNTOF(button); ++i)
			button[i] = next_input.buttons >> i & 1;

		++inputs;
		advance();
		return;
	}

	if (state != RECORDING)
		return;

	// A test runs unattended, so the app moves the ship from side to side and
	// fires.
	if (SDL_getenv("TYRIAN_REPLAY_STOP") != NULL)
	{
		static int direction = 3;
		if (from_x < 60)
			direction = 3;
		else if (from_x > 220)
			direction = -3;

		ship->x = from_x + direction;
		ship->y = from_y + (inputs % 64 < 8 ? -2 : inputs % 64 < 16 ? 2 : 0);
		*accel_x = direction;
		*accel_y = 0;
		button[0] = true;
		button[1] = inputs % 50 == 0;
		button[2] = inputs % 70 == 0;
		button[3] = inputs % 300 == 150;
	}

	ReplayInput input = {
		.dx = (int16_t)(ship->x - from_x),
		.dy = (int16_t)(ship->y - from_y),
		.accel_x = *accel_x,
		.accel_y = *accel_y,
	};
	for (unsigned int i = 0; i < COUNTOF(button); ++i)
		input.buttons |= button[i] << i;

	++inputs;
	if (!replayfile_write_input(&file, &input) ||
	    (inputs % CHECK_EVERY == 0 && !replayfile_write_check(&file, check_value())))
	{
		printf("replay: can't write the recording\n");
		stop_recording();
		return;
	}

	// With TYRIAN_REPLAY_STOP set to a number of ticks, the app exits after it
	// records that many ticks. It first writes a check value for the last
	// tick, and saves the recording and the configuration as it does when it
	// goes to the background. doc/levels.txt says how to test a replay with
	// this setting.
	static int stop_after = -1;
	if (stop_after < 0)
	{
		const char *const setting = SDL_getenv("TYRIAN_REPLAY_STOP");
		stop_after = setting != NULL ? atoi(setting) : 0;
	}
	static int recorded;
	if (stop_after > 0 && ++recorded == stop_after)
	{
		printf("replay: stopped after %u inputs\n", inputs);
		fflush(stdout);

		if (inputs % CHECK_EVERY != 0)
			replayfile_write_check(&file, check_value());
		ios_replay_flush();
		JE_saveConfiguration();
		_exit(0);
	}
}

bool ios_replay_begin_tick(void)
{
	unseen = state == RESTORING;

	// The engine pauses before it shows a tick's picture. A pause in the first
	// tick after the replay would start before the engine has shown any tick
	// of the level, so the app requests the pause in the second tick.
	if (pause_in > 0 && --pause_in == 0)
		pause_pressed = true;

	return unseen;
}

bool ios_replay_restoring(void)
{
	return unseen;
}

void ios_replay_flush(void)
{
	if (state == RECORDING && !replayfile_flush(&file))
		stop_recording();
}

void ios_replay_level_over(void)
{
	replayfile_close(&file);
	state = IDLE;

	unseen = false;
	pause_in = 0;  // a pause is still pending if the level ended within two ticks after the replay
}

void ios_replay_discard(void)
{
	stop_recording();
}
