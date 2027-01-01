// SPDX-License-Identifier: MIT
// Runs a real core without a console. Its game is a tiny program made here, as no game goes in this project.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <set>

#include "core.h"
#include "request.h"
#include "saves.h"
#include "sound.h"

using namespace player;

static int failures;
#define CHECK(what) ((what) ? void() : (void)(printf("%s:%d: %s\n", __FILE__, __LINE__, #what), failures++))

static void test_request()
{
	const Request request = parse_request("xtreme360=1\nback=\\Device\\a=b.xex\nlanguage=pt-BR\naccent=FF9A4D\nnew=x\nrom=usb0:/Roms/NES/A = B.nes\n");
	CHECK(request.rom == "usb0:/Roms/NES/A = B.nes" && request.back == "\\Device\\a=b.xex" && request.language == "pt-BR");
	CHECK(request.accent == 0xFF9A4D && request.test_frames == 0);
	const Request odd = parse_request(std::string_view("rom=x.nes\naccent=zz\njunk\n\0rom=y", 32));
	CHECK(odd.rom == "x.nes" && odd.accent == Request().accent && odd.back.empty());
	CHECK(parse_request("").rom.empty());

	CHECK(save_path("hdd:/Roms/NES/Nova.nes", ".srm") == "hdd:/Roms/NES/saves/Nova.srm");
	CHECK(save_path("a.b/No dot", ".sta") == "a.b/saves/No dot.sta");
	const std::string one = save_path("r/" + std::string(39, 'x') + "1.gb", ".srm"), two = save_path("r/" + std::string(39, 'x') + "2.gb", ".srm");
	CHECK(one != two && one.size() == strlen("r/saves/") + 42 && two.size() == one.size());
}

static void test_sound()
{
	// Each rate comes out as the same tone, without gaps, though the screen runs the game a little slow or fast.
	for (const double rate : { 32768.0, 44100.0, 48000.0 }) {
		for (const double pace : { 0.997, 1.0, 1.003 }) {
			const auto ring = std::make_unique<SoundRing>();
			ring->set_rate(rate);
			double put = 0, phase = 0;
			int crossings = 0, due = 0;
			float before = 0, left[256], right[256], largest = 0;
			for (int frame = 0; frame < 60 * 60; frame++) {
				std::vector<int16_t> sound;
				for (put += rate / 60 * pace; put >= 1; put--) {
					const auto value = static_cast<int16_t>(12000 * std::sin(phase += 2 * M_PI * 400 / rate));
					sound.insert(sound.end(), { value, static_cast<int16_t>(-value) });
				}
				ring->put(sound.data(), sound.size() / 2);
				for (due += 800; due >= 256; due -= 256) {
					ring->take(left, right, 256);
					for (int i = 0; i < 256; i++) {
						CHECK(left[i] == -right[i]);
						largest = std::max(largest, std::abs(left[i] - before));
						crossings += before < 0 && left[i] >= 0;
						before = left[i];
					}
				}
			}
			CHECK(largest < 0.03f && !ring->gaps());
			CHECK(std::abs(crossings - 400 * 60) < 400 * 60 / 100);
		}
	}
}

class Kept : public Output {
public:
	void picture(const void *rows, unsigned width, unsigned height, size_t pitch) override
	{
		pictures++;
		size = { width, height };
		colors.clear();
		for (unsigned y = 0; y < height; y++)
			for (unsigned x = 0; x < width; x++)
				colors.insert(reinterpret_cast<const uint16_t *>(static_cast<const char *>(rows) + y * pitch)[x]);
	}
	void sound(const int16_t *, size_t frames) override { heard += frames; }
	void rumble(unsigned, bool, uint16_t) override {}
	void log(const char *line) override { printf("core: %s\n", line); }

	int pictures = 0;
	size_t heard = 0;
	std::pair<unsigned, unsigned> size;
	std::set<uint16_t> colors;
};

// A cartridge with a battery that counts in its memory at every turn of its loop while A is up.
enum Kind { Nes, GameBoy, Advance };

static std::vector<uint8_t> make_game(Kind kind)
{
	if (kind == Nes) {
		std::vector<uint8_t> rom(16 + 0x4000 + 0x2000);
		memcpy(rom.data(), "NES\x1a\x01\x01\x02", 7); // mapper 0, battery
		const uint8_t code[] = {
			0x78, 0xA9, 0x3F, 0x8D, 0x06, 0x20, 0xA9, 0x00, 0x8D, 0x06, 0x20, 0xA9, 0x16, 0x8D, 0x07, 0x20, // the background's color: red
			0xA9, 0x0A, 0x8D, 0x01, 0x20, // show it
			0xA9, 0x01, 0x8D, 0x16, 0x40, 0xA9, 0x00, 0x8D, 0x16, 0x40, 0xAD, 0x16, 0x40, 0x29, 0x01, // read A
			0xD0, 0xEF, // while it's down, only that
			0xEE, 0x00, 0x60, 0x4C, 0x15, 0xC0, // count at $6000
		};
		memcpy(&rom[16], code, sizeof code);
		for (const size_t vector : { 0x3FFA, 0x3FFC, 0x3FFE })
			rom[16 + vector + 1] = 0xC0;
		return rom;
	}
	if (kind == Advance) {
		std::vector<uint8_t> rom(0x8000);
		const uint32_t code[] = {
			0xE3A00404, 0xE3A0140E, 0xE2803E13, // the registers, the battery's memory and the buttons
			0xE3A04405, 0xE3A0501F, 0xE1C450B0, 0xE3A05000, 0xE1C050B0, // the background's color: red, and show it
			0xE1D350B0, 0xE3150001, 0x0AFFFFFC, // while A is down, only that
			0xE5D16000, 0xE2866001, 0xE5C16000, 0xEAFFFFF8, // count at $0E000000
		};
		const auto write = [&](size_t at, uint32_t word) {
			for (int i = 0; i < 4; i++)
				rom[at + i] = static_cast<uint8_t>(word >> 8 * i);
		};
		write(0, 0xEA00002E);
		rom[0xB2] = 0x96;
		for (size_t i = 0; i < std::size(code); i++)
			write(0xC0 + i * 4, code[i]);
		memcpy(&rom[0x200], "SRAM_V113", 9);
		return rom;
	}
	std::vector<uint8_t> rom(0x8000);
	const uint8_t code[] = {
		0x3E, 0x0A, 0xEA, 0x00, 0x00, // open the battery's memory
		0x3E, 0x10, 0xE0, 0x00, // the buttons
		0xF0, 0x00, 0xE6, 0x01, 0x28, 0xFA, // while A is down, only that
		0x21, 0x00, 0xA0, 0x34, 0x18, 0xF4, // count at $A000
	};
	rom[0x101] = 0xC3, rom[0x102] = 0x50, rom[0x103] = 0x01;
	memcpy(&rom[0x134], "TEST", 4);
	rom[0x147] = 0x03, rom[0x149] = 0x02; // MBC1, 8 KB, battery
	memcpy(&rom[0x150], code, sizeof code);
	uint8_t sum = 0;
	for (size_t i = 0x134; i < 0x14D; i++)
		sum = static_cast<uint8_t>(sum - rom[i] - 1);
	rom[0x14D] = sum;
	return rom;
}

static void test_core(const std::string &folder)
{
	namespace fs = std::filesystem;
	fs::remove_all(folder);
	fs::create_directories(folder);
	retro_system_info about = {};
	retro_get_system_info(&about);
	const Kind kind = strstr(about.valid_extensions, "nes") ? Nes : strstr(about.valid_extensions, "gba") ? Advance : GameBoy;
	const char *const extension = kind == Nes ? ".nes" : kind == Advance ? ".gba" : ".gb";
	const std::string rom = folder + "/count" + extension;
	const std::vector<uint8_t> bytes = make_game(kind);
	FILE *const file = fopen(rom.c_str(), "wb");
	CHECK(file && fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size());
	fclose(file);

	Kept kept;
	Buttons up[PORTS] = {}, down[PORTS] = {};
	down[0].pressed = 1u << RETRO_DEVICE_ID_JOYPAD_A;
	std::vector<uint8_t> ended;
	{
		SaveWriter saves;
		Core core(kept, folder, folder);
		CHECK(!core.load(folder + "/none" + extension));
		CHECK(core.load(rom));
		CHECK(core.format() == RETRO_PIXEL_FORMAT_RGB565 && std::abs(core.frame_rate() - 60) < 0.4 && core.sound_rate() > 30000);
		CHECK(core.aspect() > 1 && core.aspect() < 1.51f);
		Battery battery(rom, saves);
		battery.load();
		const auto play = [&](int frames, const Buttons(&buttons)[PORTS]) {
			for (int i = 0; i < frames; i++) {
				core.run(buttons);
				battery.watch();
			}
		};
		play(120, up);
		const Core::Memory memory = Core::memory(RETRO_MEMORY_SAVE_RAM);
		CHECK(memory.size >= 0x2000);
		CHECK(kept.pictures > 100 && kept.size == (kind == Nes ? std::pair(256u, 224u) : kind == Advance ? std::pair(240u, 160u) : std::pair(160u, 144u)) && !kept.colors.empty());
		CHECK(kind == GameBoy || !kept.colors.contains(0));
		CHECK(std::abs(static_cast<double>(kept.heard) - 2 * core.sound_rate()) < core.sound_rate() / 10);
		// It's counting, so its save waits for it to stop.
		const uint8_t counting = memory.bytes[0];
		play(1, up);
		CHECK(memory.bytes[0] != counting);
		saves.wait();
		CHECK(!fs::exists(save_path(rom, ".srm")));
		play(180, down);
		const uint8_t stopped = memory.bytes[0];
		saves.wait();
		std::vector<uint8_t> written;
		CHECK(read_file(save_path(rom, ".srm"), written) && written.size() == memory.size && written[0] == stopped);

		const std::vector<uint8_t> state = core.state();
		CHECK(!state.empty());
		play(7, up);
		CHECK(memory.bytes[0] != stopped);
		// This one leaves the battery's memory as it is, so that going back never loses a save.
		CHECK(core.restore(state) && (kind == Advance) != (memory.bytes[0] == stopped));
		CHECK(!core.restore({}));
		play(5, up);
		battery.flush();
		ended.assign(memory.bytes, memory.bytes + memory.size);
		CHECK(saves.failed() == 0);
	}
	{
		SaveWriter saves;
		Core core(kept, folder, folder);
		CHECK(core.load(rom));
		Battery battery(rom, saves);
		battery.load();
		const Core::Memory memory = Core::memory(RETRO_MEMORY_SAVE_RAM);
		CHECK(!memcmp(memory.bytes, ended.data(), ended.size()));
		saves.write(folder + "/none/none/x.srm", { 1 });
		saves.wait();
		CHECK(saves.failed() == 1);
	}
	for (const auto &entry : fs::directory_iterator(folder + "/saves"))
		CHECK(entry.path().extension() != ".sr_");
}

int main(int argc, char **argv)
{
	setvbuf(stdout, nullptr, _IOLBF, 0);
	test_request();
	test_sound();
	test_core(argc > 1 ? argv[1] : "test-core");
	return failures ? 1 : 0;
}
