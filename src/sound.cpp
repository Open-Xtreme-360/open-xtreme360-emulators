// SPDX-License-Identifier: MIT
#include "sound.h"

#include <algorithm>

namespace player {

void SoundRing::set_rate(double rate)
{
	together_ = std::max(1u, static_cast<uint32_t>(rate / OUTPUT_RATE));
	rate_.store(static_cast<float>(rate / together_), std::memory_order_relaxed);
}

void SoundRing::put(const int16_t *stereo, size_t frames)
{
	const uint32_t tail = tail_.load(std::memory_order_acquire);
	uint32_t head = head_.load(std::memory_order_relaxed);
	for (size_t i = 0; i < frames && head - tail < ROOM; i++) {
		sum_[0] += stereo[2 * i];
		sum_[1] += stereo[2 * i + 1];
		if (++held_ < together_)
			continue;
		const auto count = static_cast<int32_t>(held_);
		ring_[head++ % ROOM] = { static_cast<int16_t>(sum_[0] / count), static_cast<int16_t>(sum_[1] / count) };
		sum_[0] = sum_[1] = 0;
		held_ = 0;
	}
	head_.store(head, std::memory_order_release);
}

void SoundRing::take(float *left, float *right, uint32_t count)
{
	const float rate = rate_.load(std::memory_order_relaxed), step_at_rate = rate / static_cast<float>(OUTPUT_RATE);
	const auto target = static_cast<uint32_t>(rate * 0.04f);
	const uint32_t head = head_.load(std::memory_order_acquire);
	uint32_t tail = tail_.load(std::memory_order_relaxed);
	// Opening fills the driver's whole queue at once, 43 ms.
	if (!playing_ && head - tail >= target * 2)
		playing_ = true;
	const float off = static_cast<float>(static_cast<int32_t>(head - tail - target)) / static_cast<float>(target);
	const float step = step_at_rate * (1 + 0.005f * std::clamp(off, -1.0f, 1.0f));
	for (uint32_t i = 0; i < count; i++) {
		if (!playing_ || head - tail < 3) {
			if (playing_)
				gaps_.fetch_add(1, std::memory_order_relaxed);
			playing_ = false;
			left[i] = right[i] = 0;
			continue;
		}
		const auto &a = ring_[tail % ROOM], &b = ring_[(tail + 1) % ROOM];
		left[i] = (a[0] + static_cast<float>(b[0] - a[0]) * position_) / 32768.0f;
		right[i] = (a[1] + static_cast<float>(b[1] - a[1]) * position_) / 32768.0f;
		position_ += step;
		const auto whole = static_cast<uint32_t>(position_);
		position_ -= static_cast<float>(whole);
		tail += whole;
	}
	tail_.store(tail, std::memory_order_release);
}

} // namespace player
