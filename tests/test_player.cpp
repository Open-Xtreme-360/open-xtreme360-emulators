// SPDX-License-Identifier: MIT
// Runs a real core without a console. Its game is a tiny program made here, as no game goes in this project.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>

#include "core.h"
#include "request.h"
#include "saves.h"
#include "sound.h"

using namespace player;
namespace fs = std::filesystem;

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
	for (const double rate : { 32045.0, 44100.0, 48000.0, 223721.0 }) {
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
	const void *middle = nullptr;
	unsigned center = 0;
	void picture(const void *rows, unsigned width, unsigned height, size_t pitch) override
	{
		pictures++;
		size = { width, height };
		middle = static_cast<const char *>(rows) + height / 2 * pitch;
		center = width / 2;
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
enum Kind { Nes, Advance, GameBoy, Snes, MegaDrive };
constexpr const char *EXTENSIONS[] = { "nes", "gba", "gb", "sfc", "md" };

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
	if (kind == Snes) {
		std::vector<uint8_t> rom(0x8000);
		const uint8_t code[] = {
			0x78, 0x9C, 0x21, 0x21, 0xA9, 0x1F, 0x8D, 0x22, 0x21, 0xA9, 0x00, 0x8D, 0x22, 0x21, // the background's color: red
			0xA9, 0x0F, 0x8D, 0x00, 0x21, 0xA9, 0x01, 0x8D, 0x00, 0x42, // show it, and read the controllers
			0xAD, 0x18, 0x42, 0x30, 0xFB, // while A is down, only that
			0xAF, 0x00, 0x00, 0x70, 0x1A, 0x8F, 0x00, 0x00, 0x70, 0x80, 0xF0, // count at $70:0000
		};
		memcpy(rom.data(), code, sizeof code);
		memcpy(&rom[0x7FC0], "COUNT                \x20\x02\x05\x03\x01", 26);
		rom[0x7FFD] = 0x80;
		uint16_t sum = 0xFF * 2;
		for (const uint8_t byte : rom)
			sum = static_cast<uint16_t>(sum + byte);
		const uint16_t ends[2] = { static_cast<uint16_t>(~sum), sum };
		for (int i = 0; i < 4; i++)
			rom[0x7FDC + static_cast<size_t>(i)] = static_cast<uint8_t>(ends[i / 2] >> i % 2 * 8);
		return rom;
	}
	if (kind == MegaDrive) {
		std::vector<uint8_t> rom(0x8000);
		const uint16_t code[] = {
			0x33FC, 0x8004, 0x00C0, 0x0004, 0x33FC, 0x8700, 0x00C0, 0x0004, // the video chip's settings
			0x23FC, 0xC000, 0x0000, 0x00C0, 0x0004, 0x33FC, 0x000E, 0x00C0, 0x0000, // the background's color: red
			0x33FC, 0x8144, 0x00C0, 0x0004, // show it
			0x13FC, 0x0040, 0x00A1, 0x0009, 0x13FC, 0x0040, 0x00A1, 0x0003, // the controller
			0x0839, 0x0005, 0x00A1, 0x0003, 0x67F6, // while C is down, only that
			0x5239, 0x0020, 0x0001, 0x60EE, // count at $200001
		};
		const auto write = [&](size_t at, uint16_t word) {
			rom[at] = static_cast<uint8_t>(word >> 8);
			rom[at + 1] = static_cast<uint8_t>(word);
		};
		write(0, 0x00FF);
		write(2, 0xFF00);
		write(6, 0x0200);
		for (size_t i = 0; i < std::size(code); i++)
			write(0x200 + i * 2, code[i]);
		memcpy(&rom[0x100], "SEGA MEGA DRIVE ", 16);
		memcpy(&rom[0x1B0], "RA\xF8\x20\x00\x20\x00\x01\x00\x20\x3F\xFF", 12);
		memcpy(&rom[0x1F0], "JUE", 3);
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

static void test_core(const std::string &folder, const char *program)
{
	fs::remove_all(folder);
	fs::create_directories(folder);
	retro_system_info about = {};
	retro_get_system_info(&about);
	const std::string plays = std::string("|") + about.valid_extensions + "|";
	Kind kind = Nes;
	while (plays.find(std::string("|") + EXTENSIONS[kind] + "|") == std::string::npos)
		kind = static_cast<Kind>(kind + 1);
	const std::string extension = std::string(".") + EXTENSIONS[kind], rom = folder + "/count" + extension;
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
		// The one byte the game counts in, wherever the core keeps it.
		const auto count = [](const Core::Memory &from) {
			unsigned sum = 0;
			for (size_t i = 0; i < 16; i++)
				sum += from.bytes[i];
			return sum;
		};
		printf("%s: %u x %u, %.2f a second, sound at %.0f, %zu KB of saves\n", EXTENSIONS[kind], kept.size.first, kept.size.second, core.frame_rate(),
			core.sound_rate(), memory.size >> 10);
		CHECK(kept.pictures > 100 && kept.size == (kind == Advance ? std::pair(240u, 160u) : kind == GameBoy ? std::pair(160u, 144u) : std::pair(256u, 224u)) && !kept.colors.empty());
		CHECK(kind == GameBoy || !kept.colors.contains(0));
		CHECK(std::abs(static_cast<double>(kept.heard) - 2 * core.sound_rate()) < core.sound_rate() / 10);
		// It's counting, so its save waits for it to stop.
		const unsigned counting = count(memory);
		play(1, up);
		CHECK(count(memory) != counting);
		saves.wait();
		CHECK(!fs::exists(save_path(rom, ".srm")));
		play(180, down);
		const unsigned stopped = count(memory);
		saves.wait();
		std::vector<uint8_t> written;
		CHECK(read_file(save_path(rom, ".srm"), written) && written.size() == memory.size && count({ written.data(), written.size() }) == stopped);

		const std::vector<uint8_t> state = core.state();
		CHECK(!state.empty());
		play(7, up);
		CHECK(count(memory) != stopped);
		// This one leaves the battery's memory as it is, so that going back never loses a save.
		CHECK(core.restore(state) && (kind == Advance) != (count(memory) == stopped));
		CHECK(!core.restore({}));
		play(5, up);
		battery.flush();
		ended.assign(memory.bytes, memory.bytes + memory.size);
		CHECK(saves.failed() == 0);
	}
	// Opened again, as the console does: a program that has just started.
	FILE *const left = fopen((folder + "/left").c_str(), "wb");
	CHECK(left && fwrite(ended.data(), 1, ended.size(), left) == ended.size());
	fclose(left);
	CHECK(!std::system((std::string(program) + " " + folder + " " + rom).c_str()));
	for (const auto &entry : fs::directory_iterator(folder + "/saves"))
		CHECK(entry.path().extension() != ".sr_");
}

// A program for it that only paints its screen: no memory card, which the core keeps itself.
static void test_playstation(const std::string &folder)
{
	fs::create_directories(folder);
	std::vector<uint8_t> file(0x1000);
	const auto write = [&](size_t at, uint32_t word) {
		for (size_t i = 0; i < 4; i++)
			file[at + i] = static_cast<uint8_t>(word >> i * 8);
	};
	memcpy(file.data(), "PS-X EXE", 8);
	write(0x10, 0x80010000); // where it starts, where it goes and its size
	write(0x18, 0x80010000);
	write(0x1C, 0x800);
	write(0x30, 0x801FFF00);
	size_t at = 0x800;
	const auto next = [&](uint32_t word) { write(at, word), at += 4; };
	const auto send = [&](uint32_t port, uint32_t word) {
		next(0x3C090000 | word >> 16); // lui t1
		next(0x35290000 | (word & 0xFFFF)); // ori t1
		next(0xAD090000 | port); // sw t1, port(t0)
	};
	next(0x3C081F80); // lui t0
	for (const uint32_t word : { 0x08000001u, 0x05000000u, 0x06C60260u, 0x07040010u, 0x03000000u })
		send(0x1814, word); // 320 x 240, shown
	for (const uint32_t word : { 0x020000FFu, 0x00000000u, 0x00F00140u })
		send(0x1810, word); // all of it red
	next(0x1000FFFF); // and there it stays
	next(0);
	// A CD with it: a volume, its folders, its root folder, and the two files the console looks for.
	constexpr char BOOT[] = "BOOT = cdrom:\\RED.EXE;1\r\nTCB = 4\r\nEVENT = 10\r\nSTACK = 801FFF00\r\n";
	constexpr uint32_t FOLDERS = 18, ROOT = 19, TEXT = 20, PROGRAM = 21, SECTORS = 400, SECTOR = 2048;
	std::vector<uint8_t> disc(SECTORS * SECTOR);
	const auto both = [&](size_t to, uint32_t value, int bytes) { // little end first, then big
		for (int i = 0; i < bytes; i++)
			disc[to + static_cast<size_t>(i)] = disc[to + static_cast<size_t>(2 * bytes - 1 - i)] = static_cast<uint8_t>(value >> i * 8);
	};
	const auto entry = [&](size_t to, const std::string &name, uint32_t sector, uint32_t bytes, bool inner) {
		const size_t size = 33 + name.size() + (name.size() % 2 ? 0 : 1);
		disc[to] = static_cast<uint8_t>(size);
		both(to + 2, sector, 4);
		both(to + 10, bytes, 4);
		disc[to + 25] = inner ? 2 : 0;
		both(to + 28, 1, 2);
		disc[to + 32] = static_cast<uint8_t>(name.size());
		memcpy(&disc[to + 33], name.data(), name.size());
		return to + size;
	};
	const size_t volume = 16 * SECTOR;
	memcpy(&disc[volume], "\1CD001\1", 7);
	memcpy(&disc[volume + 8], "PLAYSTATION", 11);
	both(volume + 80, SECTORS, 4);
	both(volume + 120, 1, 2);
	both(volume + 124, 1, 2);
	both(volume + 128, SECTOR, 2);
	both(volume + 132, 10, 4);
	disc[volume + 140] = FOLDERS;
	entry(volume + 156, std::string(1, '\0'), ROOT, SECTOR, true);
	memcpy(&disc[volume + SECTOR], "\377CD001\1", 7);
	memcpy(&disc[FOLDERS * SECTOR], "\1\0\23\0\0\0\1\0\0\0", 10);
	size_t slot = entry(ROOT * SECTOR, std::string(1, '\0'), ROOT, SECTOR, true);
	slot = entry(slot, "\1", ROOT, SECTOR, true);
	slot = entry(slot, "RED.EXE;1", PROGRAM, static_cast<uint32_t>(file.size()), false);
	entry(slot, "SYSTEM.CNF;1", TEXT, sizeof BOOT - 1, false);
	memcpy(&disc[TEXT * SECTOR], BOOT, sizeof BOOT - 1);
	memcpy(&disc[PROGRAM * SECTOR], file.data(), file.size());
	const auto decimal = [](uint32_t value) { return static_cast<char>(value / 10 << 4 | value % 10); };
	const std::string path = folder + "/red.cue";
	std::ofstream(path) << "FILE \"red.bin\" BINARY\n  TRACK 01 MODE2/2352\n    INDEX 01 00:00:00\n";
	std::ofstream tracks(folder + "/red.bin", std::ios::binary);
	for (uint32_t i = 0; i < SECTORS; i++) {
		char raw[2352] = {};
		memset(raw + 1, 0xFF, 10);
		const uint32_t at_time = i + 150;
		raw[12] = decimal(at_time / 75 / 60);
		raw[13] = decimal(at_time / 75 % 60);
		raw[14] = decimal(at_time % 75);
		raw[15] = 2;
		raw[18] = raw[22] = 8; // data
		memcpy(raw + 24, &disc[i * SECTOR], SECTOR);
		tracks.write(raw, sizeof raw);
	}
	tracks.close();

	Kept kept;
	Core core(kept, folder, folder);
	CHECK(!core.load(folder + "/none.cue"));
	CHECK(core.load(path) && core.discs() == 1 && !core.next_disc());
	const Buttons nothing[PORTS] = {};
	// The middle one, without the lowest bits, which 16 bit pictures don't have.
	const auto color = [&] {
		if (core.format() == RETRO_PIXEL_FORMAT_XRGB8888)
			return static_cast<const uint32_t *>(kept.middle)[kept.center] & 0xF8F8F8;
		const unsigned pixel = static_cast<const uint16_t *>(kept.middle)[kept.center];
		return (pixel >> 11) << 19 | (pixel >> 6 & 31) << 11 | (pixel & 31) << 3;
	};
	for (int i = 0; i < 900; i++)
		core.run(nothing);
	printf("ps1: %u x %u, %.2f a second, sound at %.0f, color %06X\n", kept.size.first, kept.size.second, core.frame_rate(), core.sound_rate(), color());
	CHECK(core.sound_rate() == 44100 && core.frame_rate() > 59 && core.frame_rate() < 60);
	CHECK(kept.size.first >= 256 && kept.size.second >= 200 && color() == 0xF80000);
	const std::vector<uint8_t> state = core.state();
	CHECK(!state.empty() && core.restore(state));
	core.run(nothing);
	CHECK(color() == 0xF80000);
}

static void test_again(const std::string &folder, const std::string &rom)
{
	Kept kept;
	SaveWriter saves;
	Core core(kept, folder, folder);
	CHECK(core.load(rom));
	Battery battery(rom, saves);
	battery.load();
	std::vector<uint8_t> left;
	CHECK(read_file(folder + "/left", left));
	// Some cores only learn how much there is as the game first uses it.
	const Core::Memory memory = Core::memory(RETRO_MEMORY_SAVE_RAM);
	CHECK(memory.size && !memcmp(memory.bytes, left.data(), std::min(left.size(), memory.size)));
	saves.write(folder + "/none/none/x.srm", { 1 });
	saves.wait();
	CHECK(saves.failed() == 1);
}

int main(int argc, char **argv)
{
	setvbuf(stdout, nullptr, _IOLBF, 0);
	if (argc > 2) {
		test_again(argv[1], argv[2]);
		return failures ? 1 : 0;
	}
	retro_system_info about = {};
	retro_get_system_info(&about);
	if (argc > 1 && strstr(about.valid_extensions, "psexe")) {
		test_playstation(argv[1]);
	} else if (argc > 1) {
		test_core(argv[1], argv[0]);
	} else {
		test_request();
		test_sound();
	}
	return failures ? 1 : 0;
}
