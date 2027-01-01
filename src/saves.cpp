// SPDX-License-Identifier: MIT
#include "saves.h"

#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "request.h"

namespace player {
namespace {

// Where a save is written before it takes the old one's place: .srm is .sr_ until then.
std::string beside(std::string path)
{
	path.back() = '_';
	return path;
}

// Beside the old one first, so a power cut leaves one of them whole.
bool replace_file(const std::string &path, const std::vector<uint8_t> &bytes)
{
	const std::string next = beside(path);
	(void)mkdir(path.substr(0, path.rfind('/')).c_str(), 0777);
	FILE *const file = fopen(next.c_str(), "wb");
	if (!file)
		return false;
	const bool whole = fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size() && !fflush(file) && !fsync(fileno(file));
	if (fclose(file) || !whole)
		return false;
	(void)remove(path.c_str());
	return !rename(next.c_str(), path.c_str());
}

} // namespace

SaveWriter::SaveWriter(std::function<void()> on_start) : on_start_(std::move(on_start)), thread_([this] { run(); }) {}

SaveWriter::~SaveWriter()
{
	{
		const std::lock_guard lock(mutex_);
		stop_ = true;
	}
	wake_.notify_one();
	thread_.join();
}

void SaveWriter::write(const std::string &path, std::vector<uint8_t> bytes)
{
	{
		const std::lock_guard lock(mutex_);
		const auto waiting = std::find_if(jobs_.begin(), jobs_.end(), [&](const Job &job) { return job.path == path; });
		if (waiting != jobs_.end())
			waiting->bytes = std::move(bytes);
		else
			jobs_.push_back({ path, std::move(bytes) });
	}
	wake_.notify_one();
}

uint32_t SaveWriter::failed() const
{
	const std::lock_guard lock(mutex_);
	return failed_;
}

void SaveWriter::wait()
{
	std::unique_lock lock(mutex_);
	idle_.wait(lock, [this] { return jobs_.empty() && !writing_; });
}

void SaveWriter::run()
{
	if (on_start_)
		on_start_();
	std::unique_lock lock(mutex_);
	for (;;) {
		wake_.wait(lock, [this] { return stop_ || !jobs_.empty(); });
		if (jobs_.empty())
			return;
		const Job job = std::move(jobs_.front());
		jobs_.erase(jobs_.begin());
		writing_ = true;
		lock.unlock();
		const bool good = replace_file(job.path, job.bytes);
		lock.lock();
		writing_ = false;
		failed_ += !good;
		if (jobs_.empty())
			idle_.notify_all();
	}
}

Battery::Battery(const std::string &rom, SaveWriter &writer)
	: writer_(writer), parts_{ { RETRO_MEMORY_SAVE_RAM, save_path(rom, ".srm"), {} }, { RETRO_MEMORY_RTC, save_path(rom, ".rtc"), {} } }
{
}

void Battery::load()
{
	for (Part &part : parts_) {
		const Core::Memory memory = Core::memory(part.kind);
		std::vector<uint8_t> kept;
		// The one beside it is whole if the power went as it took the other's place.
		if (memory.size && (read_file(part.path, kept) || read_file(beside(part.path), kept)))
			memcpy(memory.bytes, kept.data(), std::min(memory.size, kept.size()));
		part.written.assign(memory.bytes, memory.bytes + memory.size);
	}
}

void Battery::watch()
{
	if (++frame_ % 60 == 0)
		save(false);
}

void Battery::flush() { save(true); }

void Battery::save(bool changing_too)
{
	Part &ram = parts_[0];
	const Core::Memory memory = Core::memory(ram.kind);
	if (!memory.size)
		return;
	// Some cores only learn how much there is as the game first uses it.
	if (memory.size != ram.written.size())
		ram.written.resize(memory.size, 0xFF);
	if (!memcmp(memory.bytes, ram.written.data(), memory.size)) {
		seen_.clear();
	} else if (changing_too || (seen_.size() == memory.size && !memcmp(memory.bytes, seen_.data(), memory.size))) {
		ram.written.assign(memory.bytes, memory.bytes + memory.size);
		writer_.write(ram.path, ram.written);
		seen_.clear();
	} else {
		seen_.assign(memory.bytes, memory.bytes + memory.size);
	}
	// The cartridge's clock always moves, so it's only kept at the end.
	Part &clock = parts_[1];
	const Core::Memory time = Core::memory(clock.kind);
	if (changing_too && time.size)
		writer_.write(clock.path, std::vector(time.bytes, time.bytes + time.size));
}

} // namespace player
