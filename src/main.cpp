// SPDX-License-Identifier: MIT
// The player: one libretro core and one game, opened by Xtreme360 and gone back to it from the pause menu.
#include <algorithm>
#include <chrono>
#include <cinttypes>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <sys/stat.h>
#include <utility>

#include "backends/imgui_impl_xsdk.h"
#include "core.h"
#include "imgui.h"
#include "menu.h"
#include "player_shaders.h"
#include "request.h"
#include "saves.h"
#include "sound.h"
#include "xsdk/audio.h"
#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"
#include "xsdk/present.h"
#include "xsdk/shader.h"
#include "xsdk/texture.h"
#include "xsdk/thread.h"
#include "xsdk/xam.h"

namespace {

using Clock = std::chrono::steady_clock;

// The game and the drawing stay on the first hardware thread; these go on other cores.
constexpr uint32_t DISK_THREAD = 4, SOUND_THREAD = 5;
constexpr uint32_t STALL_MS = 5000;
constexpr float REFRESH = 60;
// Frames of the game for each of the screen's as RT is held.
constexpr int FAST = 4;
#ifdef PLAYER_HEAVY
constexpr uint32_t BUFFERS = 3; // a long frame now and then isn't seen
#else
constexpr uint32_t BUFFERS = 2;
#endif
#ifdef PLAYER_DUALSHOCK
constexpr bool DUALSHOCK = true; // the sticks and triggers are the game's
#else
constexpr bool DUALSHOCK = false;
#endif

float milliseconds_since(Clock::time_point start) { return std::chrono::duration<float, std::milli>(Clock::now() - start).count(); }

// The game's picture on the screen, drawn straight to it.
class Screen {
public:
	bool open()
	{
		static const XsdkVertexElement LAYOUT[] = {
			{ .usage = XSDK_USAGE_POSITION, .usage_index = 0, .format = XSDK_VERTEX_FLOAT4, .stream = 0, .offset_bytes = offsetof(Corner, place), .components = {}, .per_instance = false },
			{ .usage = XSDK_USAGE_TEXCOORD, .usage_index = 0, .format = XSDK_VERTEX_FLOAT4, .stream = 0, .offset_bytes = offsetof(Corner, texel), .components = {}, .per_instance = false },
		};
		const uint32_t strides[] = { sizeof(Corner) };
		if (!NT_SUCCESS(xsdk_shader_load(&vertex_, frame_vert.container, frame_vert.container_bytes))
			|| !NT_SUCCESS(xsdk_shader_load(&pixel_, frame_frag.container, frame_frag.container_bytes))
			|| !NT_SUCCESS(xsdk_shader_set_vertex_layout(&vertex_, LAYOUT, 2, strides)))
			return false;
		vertices_ = xsdk_gpu_alloc(sizeof(Corner) * 4);
		XsdkSampler sampler = {};
		sampler.mag_filter = sampler.min_filter = XSDK_FILTER_LINEAR;
		sampler.mip_filter = XSDK_FILTER_POINT;
		sampler.address_u = sampler.address_v = XSDK_ADDRESS_CLAMP;
		xsdk_texture_sampler_state(&sampler_, &sampler);
		return vertices_;
	}

	// One picture after another, so that the one being drawn is never written to.
	void take(const void *rows, uint32_t width, uint32_t height, uint32_t pitch, uint32_t format)
	{
		now_ = (now_ + 1) % PICTURES;
		Picture &picture = pictures_[now_];
		(void)xsdk_gpu_wait(picture.fence, STALL_MS);
		if (!picture.ready || picture.texture.width != width || picture.texture.height != height || picture.texture.format != format) {
			if (picture.ready)
				xsdk_texture_free(&picture.texture);
			picture.ready = NT_SUCCESS(xsdk_texture_create(&picture.texture, format, width, height, 1, false));
			if (!picture.ready)
				return;
		}
		xsdk_texture_upload(&picture.texture, 0, rows, pitch);
		xsdk_gpu_invalidate(picture.texture.address, picture.texture.size_bytes);
	}

	void draw(float aspect, uint32_t width, uint32_t height)
	{
		Picture &picture = pictures_[now_];
		if (!picture.ready)
			return;
		place(picture.texture, aspect, static_cast<float>(width), static_cast<float>(height));
		xsdk_gpu_set_shaders(&vertex_, &pixel_);
		xsdk_built_shader_set_literals(&frame_vert);
		xsdk_built_shader_set_literals(&frame_frag);
		xsdk_gpu_set_texture(FRAME_FRAG_SAMPLER_0_0, &picture.texture, &sampler_);
		xsdk_gpu_set_vertices(0, xsdk_gpu_address(vertices_), sizeof(Corner) * 4);
		xsdk_gpu_draw(XSDK_PRIMITIVE_TRIANGLE_STRIP, 4);
	}

	void drawn() { pictures_[now_].fence = xsdk_gpu_fence(); }

private:
	struct Corner {
		float place[4]; // in clip space, then how many of the screen's pixels one of the picture's takes
		float texel[4]; // in the picture's pixels, then its size upside down
	};
	struct Picture {
		XsdkTexture texture = {};
		uint32_t fence = 0;
		bool ready = false;
	};
	static constexpr uint32_t PICTURES = 3;

	// As tall as the screen, and as wide as the game wants to be.
	void place(const XsdkTexture &texture, float aspect, float width, float height)
	{
		const float shape[5] = { static_cast<float>(texture.width), static_cast<float>(texture.height), aspect, width, height };
		if (!memcmp(shape, placed_, sizeof shape))
			return;
		memcpy(placed_, shape, sizeof shape);
		(void)xsdk_gpu_wait(xsdk_gpu_fence(), STALL_MS);
		const float wide = std::min(height * aspect, width), tall = wide / aspect;
		Corner corners[4];
		for (int i = 0; i < 4; i++) {
			const float right = static_cast<float>(i & 1), down = static_cast<float>(i >> 1);
			corners[i] = { { (right * 2 - 1) * wide / width, (1 - down * 2) * tall / height, wide / shape[0], tall / shape[1] },
				{ right * shape[0], down * shape[1], 1 / shape[0], 1 / shape[1] } };
		}
		uint32_t words[sizeof corners / 4];
		memcpy(words, corners, sizeof corners);
		for (size_t i = 0; i < std::size(words); i++)
			vertices_[i] = words[i];
		xsdk_gpu_invalidate(xsdk_gpu_address(vertices_), sizeof corners);
	}

	XsdkShader vertex_ = {}, pixel_ = {};
	XsdkSamplerState sampler_ = {};
	volatile uint32_t *vertices_ = nullptr;
	Picture pictures_[PICTURES];
	uint32_t now_ = 0;
	float placed_[5] = {};
};

class Speaker {
public:
	void open()
	{
		if (!NT_SUCCESS(xsdk_audio_open(0))) {
			xsdk_log_write("player: no sound");
			return;
		}
		open_ = NT_SUCCESS(xsdk_thread_create_on(&thread_, 64 * 1024, feed, this, SOUND_THREAD));
		if (!open_)
			(void)xsdk_audio_close();
	}

	void close()
	{
		if (!open_)
			return;
		(void)xsdk_audio_close();
		(void)NtWaitForSingleObjectEx(thread_, USER_MODE, 0, nullptr);
		NtClose(thread_);
		open_ = false;
	}

	player::SoundRing ring;

private:
	static uint32_t feed(void *context)
	{
		auto &speaker = *static_cast<Speaker *>(context);
		for (;;) {
			float *frame;
			const NTSTATUS status = xsdk_audio_next_frame(100, &frame);
			if (status == STATUS_IO_TIMEOUT)
				continue;
			if (!NT_SUCCESS(status))
				return 0;
			constexpr uint32_t SAMPLES = XSDK_AUDIO_FRAME_SAMPLES, FRONT = XSDK_AUDIO_CENTER, ALL = XSDK_AUDIO_CHANNELS;
			speaker.ring.take(frame + XSDK_AUDIO_FRONT_LEFT * SAMPLES, frame + XSDK_AUDIO_FRONT_RIGHT * SAMPLES, SAMPLES);
			memset(frame + FRONT * SAMPLES, 0, (ALL - FRONT) * SAMPLES * sizeof(float));
			xsdk_audio_queue_frame();
		}
	}

	HANDLE thread_ = {};
	bool open_ = false;
};

class Player final : public player::Output {
public:
	explicit Player(player::Request request)
		: request_(std::move(request)), menu_(request_.language, request_.accent, name_of(request_.rom)), saves_([] { (void)xsdk_thread_move(DISK_THREAD); })
	{
	}

	void run();

private:
	// What the controllers hold, and what of the menu's was pressed since the last frame.
	struct Pads {
		player::Buttons game[player::PORTS];
		uint16_t pressed = 0;
		bool menu = false, fast = false;
	};

	static std::string name_of(const std::string &rom)
	{
		const size_t start = rom.find_last_of("/\\") + 1, dot = rom.rfind('.');
		return rom.substr(start, dot > start && dot != std::string::npos ? dot - start : std::string::npos);
	}

	void picture(const void *rows, unsigned width, unsigned height, size_t pitch) override
	{
		if (drawing_)
			screen_.take(rows, width, height, static_cast<uint32_t>(pitch),
				core_->format() == RETRO_PIXEL_FORMAT_XRGB8888 ? XSDK_FORMAT_A8R8G8B8 : XSDK_FORMAT_R5G6B5);
	}
	void sound(const int16_t *stereo, size_t frames) override
	{
		if (!fast_)
			speaker_.ring.put(stereo, frames);
	}
	void rumble(unsigned port, bool strong, uint16_t strength) override
	{
		if (port >= player::PORTS)
			return;
		INPUT_VIBRATION &motors = motors_[port];
		(strong ? motors.left_motor_speed : motors.right_motor_speed) = strength;
		(void)XamInputSetState(port, 0, &motors);
	}
	void log(const char *line) override { xsdk_log_write("core: %s", line); }

	Pads read_pads();
	void step(const Pads &pads);
	void choose(player::Choice choice);
	void still();
	void report() const;
#ifdef PLAYER_DEV
	void test(Pads &pads);
	void shoot(const char *file, uint32_t address) const;
	const char *shot_ = nullptr;
#endif

	const player::Request request_;
	player::Menu menu_;
	player::SaveWriter saves_;
	std::optional<player::Core> core_;
	std::optional<player::Battery> battery_;
	Screen screen_;
	Speaker speaker_;
	INPUT_VIBRATION motors_[player::PORTS] = {};
	HANDLE system_events_ = XamNotifyCreateListener(1, 0);
	uint32_t width_ = 0, height_ = 0;
	bool drawing_ = true, fast_ = false, leaving_ = false;
	bool system_menu_ = false; // the Xbox's, over the game
	bool let_go_ = false; // what's held since a menu isn't the game's until it's let go
	uint16_t held_ = 0;
	float owed_ = 0; // the game's frames still to run, when it isn't near 60 a second
	uint32_t failed_saves_ = 0;
	uint32_t frames_ = 0, slow_ = 0, not_ours_ = 0;
	float worst_ = 0, total_ = 0;
};

Player::Pads Player::read_pads()
{
	constexpr int16_t STICK = 14000, REST = 6000;
	constexpr uint8_t TRIGGER = 100;
	struct Pair {
		uint16_t pad;
		unsigned button;
	};
	constexpr Pair COMMON[] = {
		{ INPUT_GAMEPAD_DPAD_UP, RETRO_DEVICE_ID_JOYPAD_UP }, { INPUT_GAMEPAD_DPAD_DOWN, RETRO_DEVICE_ID_JOYPAD_DOWN },
		{ INPUT_GAMEPAD_DPAD_LEFT, RETRO_DEVICE_ID_JOYPAD_LEFT }, { INPUT_GAMEPAD_DPAD_RIGHT, RETRO_DEVICE_ID_JOYPAD_RIGHT },
		{ INPUT_GAMEPAD_START, RETRO_DEVICE_ID_JOYPAD_START }, { INPUT_GAMEPAD_BACK, RETRO_DEVICE_ID_JOYPAD_SELECT },
		{ INPUT_GAMEPAD_LEFT_SHOULDER, RETRO_DEVICE_ID_JOYPAD_L }, { INPUT_GAMEPAD_RIGHT_SHOULDER, RETRO_DEVICE_ID_JOYPAD_R },
#ifdef PLAYER_TWO_BUTTONS
		// By their letters, and B on X too, where the thumb holds it while pressing A.
		{ INPUT_GAMEPAD_A, RETRO_DEVICE_ID_JOYPAD_A }, { INPUT_GAMEPAD_B, RETRO_DEVICE_ID_JOYPAD_B }, { INPUT_GAMEPAD_X, RETRO_DEVICE_ID_JOYPAD_B },
#else
		// By their places.
		{ INPUT_GAMEPAD_A, RETRO_DEVICE_ID_JOYPAD_B }, { INPUT_GAMEPAD_B, RETRO_DEVICE_ID_JOYPAD_A },
		{ INPUT_GAMEPAD_X, RETRO_DEVICE_ID_JOYPAD_Y }, { INPUT_GAMEPAD_Y, RETRO_DEVICE_ID_JOYPAD_X },
#endif
#ifdef PLAYER_DUALSHOCK
		{ INPUT_GAMEPAD_LEFT_THUMB, RETRO_DEVICE_ID_JOYPAD_L3 }, { INPUT_GAMEPAD_RIGHT_THUMB, RETRO_DEVICE_ID_JOYPAD_R3 },
#endif
	};
	constexpr uint16_t BOTH_STICKS = INPUT_GAMEPAD_LEFT_THUMB | INPUT_GAMEPAD_RIGHT_THUMB;
	Pads pads;
	uint16_t held = 0;
	for (uint32_t port = 0; port < player::PORTS; port++) {
		INPUT_STATE state = {};
		if (XamInputGetState(port, 0, &state) != ERROR_SUCCESS)
			continue;
		const INPUT_GAMEPAD &pad = state.gamepad;
		uint16_t buttons = pad.buttons;
		buttons |= pad.thumb_ly > STICK ? INPUT_GAMEPAD_DPAD_UP : pad.thumb_ly < -STICK ? INPUT_GAMEPAD_DPAD_DOWN : 0;
		buttons |= pad.thumb_lx > STICK ? INPUT_GAMEPAD_DPAD_RIGHT : pad.thumb_lx < -STICK ? INPUT_GAMEPAD_DPAD_LEFT : 0;
		player::Buttons &game = pads.game[port];
		for (const Pair &pair : COMMON) {
			if ((DUALSHOCK ? pad.buttons : buttons) & pair.pad)
				game.pressed |= static_cast<uint16_t>(1u << pair.button);
		}
		if (DUALSHOCK) {
			game.pressed |= static_cast<uint16_t>((pad.left_trigger > TRIGGER) << RETRO_DEVICE_ID_JOYPAD_L2 | (pad.right_trigger > TRIGGER) << RETRO_DEVICE_ID_JOYPAD_R2);
		}
		const auto down = [](int16_t up) { return static_cast<int16_t>(up == INT16_MIN ? INT16_MAX : -up); };
		game.sticks[0][0] = pad.thumb_lx;
		game.sticks[0][1] = down(pad.thumb_ly);
		game.sticks[1][0] = pad.thumb_rx;
		game.sticks[1][1] = down(pad.thumb_ry);
		// A worn stick at rest isn't moving.
		for (int16_t(&stick)[2] : game.sticks) {
			if (std::abs(stick[0]) < REST && std::abs(stick[1]) < REST)
				stick[0] = stick[1] = 0;
		}
		pads.menu |= (pad.buttons & BOTH_STICKS) == BOTH_STICKS;
		pads.fast |= !DUALSHOCK && pad.right_trigger > TRIGGER;
		held |= buttons;
	}
	pads.pressed = held & static_cast<uint16_t>(~held_);
	held_ = held;
	return pads;
}

void Player::step(const Pads &pads)
{
	static constexpr player::Buttons NOTHING[player::PORTS] = {};
	let_go_ = let_go_ && held_;
	fast_ = pads.fast;
	const auto rate = static_cast<float>(core_->frame_rate());
	// The sound makes up for what little these are off by.
	const bool same = rate > REFRESH * 0.994f && rate < REFRESH * 1.006f;
	owed_ = same ? 1 : std::min(owed_ + rate / REFRESH, 3.0f);
	const int runs = static_cast<int>(owed_) * (fast_ ? FAST : 1);
	owed_ -= static_cast<float>(static_cast<int>(owed_));
	speaker_.ring.set_rate(core_->sound_rate());
	for (int i = 0; i < runs; i++) {
		drawing_ = i + 1 == runs;
		core_->run(let_go_ ? NOTHING : pads.game);
		battery_->watch();
	}
	const uint32_t failed = saves_.failed();
	if (failed != failed_saves_)
		menu_.notice("not_saved");
	failed_saves_ = failed;
}

// No motor keeps going under a menu.
void Player::still()
{
	for (uint32_t port = 0; port < player::PORTS; port++) {
		INPUT_VIBRATION &motors = motors_[port];
		if (!motors.left_motor_speed && !motors.right_motor_speed)
			continue;
		motors = {};
		(void)XamInputSetState(port, 0, &motors);
	}
}

void Player::choose(player::Choice choice)
{
	using player::Choice;
	if (choice == Choice::None)
		return;
	const std::string state = player::save_path(request_.rom, ".sta");
	if (choice == Choice::SaveState) {
		std::vector<uint8_t> bytes = core_->state();
		menu_.notice(bytes.empty() ? "not_saved" : "saved");
		if (!bytes.empty())
			saves_.write(state, std::move(bytes));
	} else if (choice == Choice::LoadState) {
		saves_.wait();
		std::vector<uint8_t> bytes;
		menu_.notice(player::read_file(state, bytes) && core_->restore(bytes) ? "loaded" : "no_state");
	} else if (choice == Choice::Disc) {
		if (core_->next_disc())
			menu_.notice("disc_in");
	} else if (choice == Choice::Reset) {
		core_->reset();
	}
	leaving_ = choice == Choice::Leave;
	menu_.show(false);
	let_go_ = true;
}

void Player::report() const
{
	XsdkPresentStats shown;
	xsdk_present_stats(&shown);
	xsdk_log_write("player: %u frames, %.2f ms each, %.2f the longest, %u over 16 ms, %u late on the screen, %u gaps in the sound",
		static_cast<unsigned>(frames_), static_cast<double>(frames_ ? total_ / static_cast<float>(frames_) : 0), static_cast<double>(worst_),
		static_cast<unsigned>(slow_), static_cast<unsigned>(shown.missed - not_ours_), static_cast<unsigned>(speaker_.ring.gaps()));
}

#ifdef PLAYER_DEV
// Plays alone: some of everything, with pictures of it, and back to the launcher.
void Player::test(Pads &pads)
{
	const uint32_t end = request_.test_frames;
	if (!end)
		return;
	const auto press = [&](uint32_t frame, unsigned button) {
		if (frames_ >= frame && frames_ < frame + 6)
			pads.game[0].pressed |= static_cast<uint16_t>(1u << button);
	};
	press(end / 4, RETRO_DEVICE_ID_JOYPAD_START);
	press(end / 3, RETRO_DEVICE_ID_JOYPAD_A);
	if (frames_ == end / 2) {
		shot_ = "player-1.tga";
		choose(player::Choice::SaveState);
	}
	if (frames_ == end / 2 + 30)
		choose(player::Choice::LoadState);
	if (frames_ == end - 60 && !menu_.open())
		pads.menu = true;
	if (menu_.open()) {
		static uint32_t shown = 0;
		if (++shown == 10)
			shot_ = "player-2.tga";
		if (shown == 30)
			leaving_ = true;
	}
}

void Player::shoot(const char *name, uint32_t address) const
{
	XsdkTexture frame;
	const std::string path = request_.rom.substr(0, request_.rom.find('/') + 1) + name;
	FILE *const file = fopen(path.c_str(), "wb");
	if (!file || !NT_SUCCESS(xsdk_gpu_wait(xsdk_gpu_fence(), STALL_MS))
		|| !NT_SUCCESS(xsdk_texture_init(&frame, XSDK_FORMAT_A8R8G8B8, width_, height_, 1, true)))
		return;
	xsdk_texture_attach(&frame, xsdk_present_pixels(address));
	std::vector<uint8_t> row(size_t{ width_ } * 4);
	const uint8_t header[18] = { 0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, static_cast<uint8_t>(width_), static_cast<uint8_t>(width_ >> 8),
		static_cast<uint8_t>(height_), static_cast<uint8_t>(height_ >> 8), 32, 0x28 };
	fwrite(header, 1, sizeof header, file);
	for (uint32_t y = 0; y < height_; y++) {
		xsdk_texture_download_rows(&frame, 0, y, 1, row.data(), width_ * 4);
		fwrite(row.data(), 1, row.size(), file);
	}
	fclose(file);
}
#endif

void Player::run()
{
	if (!NT_SUCCESS(xsdk_present_open(XSDK_DISPLAY_1080P, BUFFERS, 1, &width_, &height_)) || !screen_.open())
		return;
	const std::string saves = request_.rom.substr(0, request_.rom.find_last_of("/\\") + 1) + "saves";
	if (!request_.rom.empty())
		(void)mkdir(saves.c_str(), 0777);
	core_.emplace(*this, "game:/bios", saves);
	if (request_.rom.empty() || !core_->load(request_.rom)) {
		xsdk_log_write("player: can't open %s", request_.rom.c_str());
		menu_.fail();
	} else {
		battery_.emplace(request_.rom, saves_);
		battery_->load();
		speaker_.open();
		menu_.offer(core_->discs() > 1, !DUALSHOCK);
		menu_.notice("open");
	}
	const bool playing = battery_.has_value();
	Clock::time_point last = Clock::now();
	// Ending with the Xbox menu open freezes the console.
	while (!leaving_ || system_menu_) {
		constexpr uint32_t XN_SYS_UI = 9;
		uint32_t id = 0, open = 0;
		while (system_events_ && XNotifyGetNext(system_events_, 0, &id, &open)) {
			if (id == XN_SYS_UI)
				system_menu_ = open;
		}
		uint32_t address;
		while (!NT_SUCCESS(xsdk_present_begin(&address, STALL_MS)))
			;
		const Clock::time_point began = Clock::now();
		const float seconds = std::min(0.1f, std::chrono::duration<float>(began - last).count());
		last = began;

		Pads pads = read_pads();
#ifdef PLAYER_DEV
		test(pads);
#endif
		if (playing && pads.menu && !menu_.open() && !let_go_)
			menu_.show(true);
		choose(menu_.update(pads.pressed, seconds));
		if (playing && !menu_.open() && !system_menu_ && !leaving_)
			step(pads);
		else
			still();

		// Only color, which is all that fits at 1920x1080.
		xsdk_gpu_set_resolve_clears(true, false);
		xsdk_gpu_set_target_at(width_, height_, 0, 0);
		if (playing)
			screen_.draw(core_->aspect(), width_, height_);
		if (menu_.anything()) {
			ImGui_ImplXsdk_NewFrame(width_, height_);
			ImGui::NewFrame();
			menu_.draw(*ImGui::GetBackgroundDrawList(), static_cast<float>(height_));
			ImGui::Render();
			ImGui_ImplXsdk_RenderDrawData(ImGui::GetDrawData());
		}
		xsdk_gpu_resolve(address, width_, height_, 0xFF000000);
		screen_.drawn();
		const float took = milliseconds_since(began);
		total_ += took;
		worst_ = std::max(worst_, took);
		slow_ += took > 16;
		frames_++;
		xsdk_present_end();
#ifdef PLAYER_DEV
		// The pictures' own time isn't the player's.
		static uint32_t before = 0, quiet = 0;
		XsdkPresentStats shown;
		xsdk_present_stats(&shown);
		if (quiet && !--quiet)
			not_ours_ += shown.missed - before;
		if (shot_) {
			before = shown.missed;
			quiet = 8;
			shoot(std::exchange(shot_, nullptr), address);
		}
#endif
	}
	still();
	if (playing)
		battery_->flush();
	saves_.wait();
	speaker_.close();
	report();
	battery_.reset();
	core_.reset();
	(void)xsdk_launch(request_.back.c_str(), "", 0);
}

// The launcher names the internal memory xtmu:, which has another device on each model.
void name_internal_memory()
{
	const auto name = [](const char *text) {
		ANSI_STRING string = {};
		string.length = static_cast<uint16_t>(strlen(text));
		string.maximum_length = static_cast<uint16_t>(string.length + 1);
		string.pointer = text;
		return string;
	};
	const ANSI_STRING link = name("\\??\\xtmu:");
	for (const char *const device : { "\\Device\\BuiltInMuMmc\\Storage", "\\Device\\BuiltInMuUsb\\Storage", "\\Device\\BuiltInMuSfc" }) {
		const ANSI_STRING target = name(device);
		struct stat found;
		if (NT_SUCCESS(ObCreateSymbolicLink(&link, &target)) && !stat("xtmu:/Roms", &found))
			return;
		(void)ObDeleteSymbolicLink(&link);
	}
}

} // namespace

int main()
{
	char data[XSDK_LAUNCH_DATA_MAX_BYTES + 1] = {};
	const size_t size = std::min(xsdk_launch_data(data, sizeof data - 1), sizeof data - 1);
	player::Request request = player::parse_request({ data, size });
	if (request.back.empty())
		request.back = "\\Device\\Flash\\dash.xex";
#ifdef PLAYER_DEV
	if (FILE *const file = fopen("game:/test.txt", "r")) {
		(void)fscanf(file, "%" SCNu32, &request.test_frames);
		fclose(file);
	}
#endif
	if (request.rom.starts_with("xtmu:"))
		name_internal_memory();
	if (!NT_SUCCESS(xsdk_gpu_open()))
		return 1;
	ImGui::CreateContext();
	ImGui::GetIO().IniFilename = nullptr;
	xsdk_gpu_set_depth_clear(1.0f, 0);
	if (!ImGui_ImplXsdk_Init())
		return 1;
	// It outlives the thread that plays the sound, and is too large for the stack.
	static std::optional<Player> player;
	player.emplace(std::move(request));
	player->run();
	return 1;
}
