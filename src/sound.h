// SPDX-License-Identifier: MIT
// The core's sound on its way to the console's 48 kHz: one thread puts it in, another takes it out.
#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace player {

class SoundRing {
public:
	static constexpr uint32_t ROOM = 8192; // frames, a power of two
	static constexpr uint32_t OUTPUT_RATE = 48000;

	void set_rate(double rate); // before the sound it's for, on the thread that puts it
	void put(const int16_t *stereo, size_t frames);
	// Fills count samples of each side. It leans up to half a percent on the speed, to hold what's waiting near 40 ms:
	// the screen paces the game a little off its own rate. Silent from running dry until there's enough again.
	void take(float *left, float *right, uint32_t count);
	uint32_t gaps() const { return gaps_.load(std::memory_order_relaxed); }

private:
	std::array<std::array<int16_t, 2>, ROOM> ring_ = {};
	std::atomic<uint32_t> head_ = 0, tail_ = 0, gaps_ = 0;
	std::atomic<float> rate_ = 48000.0f;
	// A core that gives every step of its chip's clock has each few frames made into one as they come in.
	uint32_t together_ = 1, held_ = 0;
	int32_t sum_[2] = {};
	float position_ = 0;
	bool playing_ = false;
};

} // namespace player
