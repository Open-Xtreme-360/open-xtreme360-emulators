// SPDX-License-Identifier: MIT
// The libretro core linked in: what it asks of its host, without anything of the console.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <libretro.h>

namespace player {

// What the core gives as it runs. Called within run(), on its thread.
class Output {
public:
	virtual ~Output() = default;
	// rows is pitch bytes apart; the pixels are as Core::format() says.
	virtual void picture(const void *rows, unsigned width, unsigned height, size_t pitch) = 0;
	virtual void sound(const int16_t *stereo, size_t frames) = 0;
	virtual void rumble(unsigned port, bool strong, uint16_t strength) = 0;
	virtual void log(const char *line) = 0;
};

constexpr unsigned PORTS = 4;

struct Buttons {
	uint16_t pressed = 0; // a bit for each RETRO_DEVICE_ID_JOYPAD_
	int16_t sticks[2][2] = {}; // left and right, x and y, which grows downwards
};

// A core holds its game in globals, so there's only one.
class Core {
public:
	Core(Output &output, const std::string &system_folder, const std::string &save_folder);
	~Core();
	Core(const Core &) = delete;
	Core &operator=(const Core &) = delete;

	bool load(const std::string &rom);
	void run(const Buttons (&buttons)[PORTS]);
	void reset();

	retro_pixel_format format() const;
	double frame_rate() const; // may change as it runs
	double sound_rate() const;
	float aspect() const;
	std::vector<uint8_t> state() const; // empty if it can't
	bool restore(const std::vector<uint8_t> &state);
	unsigned discs() const; // the game's, when it says how many it has
	bool next_disc();
	// The memory a cartridge's battery keeps: RETRO_MEMORY_SAVE_RAM or RETRO_MEMORY_RTC.
	struct Memory {
		uint8_t *bytes;
		size_t size;
	};
	static Memory memory(unsigned kind);

private:
	bool loaded_ = false;
	std::vector<uint8_t> rom_;
};

bool read_file(const std::string &path, std::vector<uint8_t> &bytes);

} // namespace player
