// SPDX-License-Identifier: MIT
// Writes saves on a thread of its own, so that no frame waits for the disk.
#pragma once

#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core.h"

namespace player {

class SaveWriter {
public:
	explicit SaveWriter(std::function<void()> on_start = {});
	~SaveWriter(); // once all is written

	// The newest bytes for a path take the place of any still waiting.
	void write(const std::string &path, std::vector<uint8_t> bytes);
	// How many writes failed so far.
	uint32_t failed() const;
	void wait(); // for all that's waiting

private:
	struct Job {
		std::string path;
		std::vector<uint8_t> bytes;
	};
	void run();

	mutable std::mutex mutex_;
	std::condition_variable wake_, idle_;
	std::vector<Job> jobs_;
	bool writing_ = false, stop_ = false;
	uint32_t failed_ = 0;
	std::function<void()> on_start_;
	std::thread thread_;
};

// What a cartridge's battery keeps, loaded with the game and written a moment after the game changes it.
class Battery {
public:
	Battery(const std::string &rom, SaveWriter &writer);
	void load();
	void watch(); // after every frame
	void flush();

private:
	struct Part {
		unsigned kind;
		std::string path;
		std::vector<uint8_t> written;
	};
	void save(bool changing_too);

	SaveWriter &writer_;
	std::vector<Part> parts_;
	std::vector<uint8_t> seen_; // as it was at the last look, to tell when the game is done writing
	uint32_t frame_ = 0;
};

} // namespace player
