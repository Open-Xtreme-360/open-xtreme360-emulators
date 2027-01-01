// SPDX-License-Identifier: MIT
#include "core.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>

namespace player {
namespace {

Output *output;
std::string system_folder, save_folder;
std::map<std::string, std::string, std::less<>> options;
retro_pixel_format pixels = RETRO_PIXEL_FORMAT_0RGB1555;
retro_system_av_info info;
Buttons pads[PORTS];
retro_disk_control_callback drive;

// Where we'd rather not have the core's own default.
const std::map<std::string, std::string, std::less<>> CHOSEN = {
	{ "gambatte_gb_colorization", "auto" }, // as a Game Boy Color shows them
	// The game on the console's first processor core and its picture on the second.
	{ "supafaust_thread_affinity_emu", "0x1" },
	{ "supafaust_thread_affinity_ppu", "0x4" },
	{ "swanstation_GPU_Renderer", "Software" },
	{ "swanstation_GPU_UseThread", "true" },
	{ "swanstation_CDROM_ReadThread", "true" },
	{ "swanstation_CPU_FastmemMode", "Disabled" },
};

void core_log(retro_log_level level, const char *format, ...)
{
	if (level < RETRO_LOG_WARN)
		return;
	char line[256];
	va_list arguments;
	va_start(arguments, format);
	vsnprintf(line, sizeof line, format, arguments);
	va_end(arguments);
	line[strcspn(line, "\r\n")] = '\0';
	output->log(line);
}

bool set_rumble(unsigned port, retro_rumble_effect effect, uint16_t strength)
{
	output->rumble(port, effect == RETRO_RUMBLE_STRONG, strength);
	return true;
}

// "A description; the default|another|another"
void keep_options(const retro_variable *variable)
{
	for (; variable->key; variable++) {
		if (!variable->value)
			continue;
		const char *value = strchr(variable->value, ';');
		if (!value)
			continue;
		value += strspn(value, "; ");
		const auto chosen = CHOSEN.find(variable->key);
		options[variable->key] = chosen != CHOSEN.end() ? chosen->second : std::string(value, strcspn(value, "|"));
	}
}

bool environment(unsigned command, void *data)
{
	switch (command) {
	case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
		static_cast<retro_log_callback *>(data)->log = core_log;
		return true;
	case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
		*static_cast<const char **>(data) = system_folder.c_str();
		return true;
	case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
		*static_cast<const char **>(data) = save_folder.c_str();
		return true;
	case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: {
		const auto format = *static_cast<const retro_pixel_format *>(data);
		if (format != RETRO_PIXEL_FORMAT_RGB565 && format != RETRO_PIXEL_FORMAT_XRGB8888)
			return false;
		pixels = format;
		return true;
	}
	// The oldest way to tell options, which every core still knows and is all that's needed here.
	case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION:
		*static_cast<unsigned *>(data) = 0;
		return true;
	case RETRO_ENVIRONMENT_SET_VARIABLES:
		keep_options(static_cast<const retro_variable *>(data));
		return true;
	case RETRO_ENVIRONMENT_GET_VARIABLE: {
		auto *const variable = static_cast<retro_variable *>(data);
		const auto option = options.find(variable->key);
		variable->value = option == options.end() ? nullptr : option->second.c_str();
		return variable->value;
	}
	case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
		*static_cast<bool *>(data) = false;
		return true;
	case RETRO_ENVIRONMENT_GET_CAN_DUPE:
		*static_cast<bool *>(data) = true;
		return true;
	case RETRO_ENVIRONMENT_GET_RUMBLE_INTERFACE:
		static_cast<retro_rumble_interface *>(data)->set_rumble_state = set_rumble;
		return true;
	case RETRO_ENVIRONMENT_SET_GEOMETRY:
		info.geometry = static_cast<const retro_system_av_info *>(data)->geometry;
		return true;
	case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO:
		info = *static_cast<const retro_system_av_info *>(data);
		return true;
	case RETRO_ENVIRONMENT_SET_DISK_CONTROL_INTERFACE:
		drive = *static_cast<const retro_disk_control_callback *>(data);
		return true;
	case RETRO_ENVIRONMENT_SET_MESSAGE:
		output->log(static_cast<const retro_message *>(data)->msg);
		return true;
	case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
		return true;
	default:
		return false;
	}
}

void picture(const void *rows, unsigned width, unsigned height, size_t pitch)
{
	if (rows)
		output->picture(rows, width, height, pitch);
}

void sample(int16_t left, int16_t right)
{
	const int16_t both[2] = { left, right };
	output->sound(both, 1);
}

size_t samples(const int16_t *stereo, size_t frames)
{
	output->sound(stereo, frames);
	return frames;
}

void poll() {}

int16_t input(unsigned port, unsigned device, unsigned index, unsigned id)
{
	if (port >= PORTS)
		return 0;
	const Buttons &pad = pads[port];
	if ((device & RETRO_DEVICE_MASK) == RETRO_DEVICE_ANALOG)
		return index < 2 && id < 2 ? pad.sticks[index][id] : 0;
	if ((device & RETRO_DEVICE_MASK) != RETRO_DEVICE_JOYPAD)
		return 0;
	if (id == RETRO_DEVICE_ID_JOYPAD_MASK)
		return static_cast<int16_t>(pad.pressed);
	return id < 16 ? pad.pressed >> id & 1 : 0;
}

} // namespace

bool read_file(const std::string &path, std::vector<uint8_t> &bytes)
{
	FILE *const file = fopen(path.c_str(), "rb");
	if (!file)
		return false;
	// Far more than any cartridge.
	constexpr long LARGEST = 64 << 20;
	fseek(file, 0, SEEK_END);
	const long size = ftell(file);
	fseek(file, 0, SEEK_SET);
	bool good = size > 0 && size <= LARGEST;
	if (good) {
		bytes.resize(static_cast<size_t>(size));
		good = fread(bytes.data(), 1, bytes.size(), file) == bytes.size();
	}
	fclose(file);
	return good;
}

Core::Core(Output &to, const std::string &system, const std::string &saves)
{
	output = &to;
	system_folder = system;
	save_folder = saves;
	retro_set_environment(environment);
	retro_init();
	retro_set_video_refresh(picture);
	retro_set_audio_sample(sample);
	retro_set_audio_sample_batch(samples);
	retro_set_input_poll(poll);
	retro_set_input_state(input);
}

Core::~Core()
{
	if (loaded_)
		retro_unload_game();
	retro_deinit();
}

bool Core::load(const std::string &rom)
{
	retro_system_info about = {};
	retro_get_system_info(&about);
	retro_game_info game = {};
	game.path = rom.c_str();
	if (!about.need_fullpath) {
		if (!read_file(rom, rom_))
			return false;
		game.data = rom_.data();
		game.size = rom_.size();
	}
#ifdef PLAYER_DUALSHOCK
	// It's plugged in before the console is turned on.
	constexpr unsigned PAD = RETRO_DEVICE_SUBCLASS(RETRO_DEVICE_ANALOG, 0);
#else
	constexpr unsigned PAD = RETRO_DEVICE_JOYPAD;
#endif
	const auto plug_in = [] {
		for (unsigned port = 0; port < 2; port++)
			retro_set_controller_port_device(port, PAD);
	};
	if (PAD != RETRO_DEVICE_JOYPAD)
		plug_in();
	// Some would open their console with nothing in it.
	FILE *const there = fopen(rom.c_str(), "rb");
	if (!there)
		return false;
	fclose(there);
	loaded_ = retro_load_game(&game);
	if (loaded_) {
		retro_get_system_av_info(&info);
		if (PAD == RETRO_DEVICE_JOYPAD)
			plug_in();
	}
	return loaded_;
}

void Core::run(const Buttons (&buttons)[PORTS])
{
	memcpy(pads, buttons, sizeof pads);
	retro_run();
}

void Core::reset() { retro_reset(); }
retro_pixel_format Core::format() const { return pixels; }
double Core::frame_rate() const { return info.timing.fps > 1 ? info.timing.fps : 60; }
double Core::sound_rate() const { return info.timing.sample_rate > 1 ? info.timing.sample_rate : 48000; }

float Core::aspect() const
{
	const retro_game_geometry &shape = info.geometry;
	return shape.aspect_ratio > 0 ? shape.aspect_ratio : static_cast<float>(shape.base_width) / static_cast<float>(shape.base_height ? shape.base_height : 1);
}

std::vector<uint8_t> Core::state() const
{
	std::vector<uint8_t> bytes(retro_serialize_size());
	if (bytes.empty() || !retro_serialize(bytes.data(), bytes.size()))
		bytes.clear();
	return bytes;
}

bool Core::restore(const std::vector<uint8_t> &state)
{
	return !state.empty() && retro_unserialize(state.data(), state.size());
}

unsigned Core::discs() const { return drive.get_num_images ? std::max(1u, drive.get_num_images()) : 1; }

bool Core::next_disc()
{
	return discs() > 1 && drive.set_eject_state(true) && drive.set_image_index((drive.get_image_index() + 1) % discs()) && drive.set_eject_state(false);
}

Core::Memory Core::memory(unsigned kind)
{
	const size_t size = retro_get_memory_size(kind);
	auto *const bytes = static_cast<uint8_t *>(retro_get_memory_data(kind));
	return { bytes, bytes ? size : 0 };
}

} // namespace player
