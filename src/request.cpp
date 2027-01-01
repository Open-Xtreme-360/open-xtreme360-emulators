// SPDX-License-Identifier: MIT
#include "request.h"

#include <charconv>
#include <cstdio>

namespace player {

Request parse_request(std::string_view data)
{
	Request request;
	data = data.substr(0, data.find('\0'));
	while (!data.empty()) {
		const size_t end = data.find('\n');
		const std::string_view line = data.substr(0, end);
		data = end == std::string_view::npos ? std::string_view() : data.substr(end + 1);
		const size_t equals = line.find('=');
		if (equals == std::string_view::npos)
			continue;
		const std::string_view name = line.substr(0, equals), value = line.substr(equals + 1);
		const auto number = [&](uint32_t &into, int base) {
			uint32_t read = 0;
			if (std::from_chars(value.data(), value.data() + value.size(), read, base).ptr == value.data() + value.size() && !value.empty())
				into = read;
		};
		if (name == "rom")
			request.rom = value;
		else if (name == "back")
			request.back = value;
		else if (name == "language")
			request.language = value;
		else if (name == "accent")
			number(request.accent, 16);
		else if (name == "test")
			number(request.test_frames, 10);
	}
	return request;
}

std::string save_path(const std::string &rom, std::string_view extension)
{
	constexpr size_t LONGEST = 38;
	const size_t slash = rom.find_last_of("/\\");
	const size_t start = slash == std::string::npos ? 0 : slash + 1;
	const size_t dot = rom.rfind('.');
	std::string name = rom.substr(start, dot == std::string::npos || dot <= start ? std::string::npos : dot - start);
	if (name.size() > LONGEST) {
		// Two long names may differ only at the end.
		uint32_t hash = 2166136261u;
		for (const char c : name)
			hash = (hash ^ static_cast<uint8_t>(c)) * 16777619u;
		char end[8];
		snprintf(end, sizeof end, "~%04x", static_cast<unsigned>(hash & 0xFFFF));
		name = name.substr(0, LONGEST - 5) + end;
	}
	return rom.substr(0, start) + "saves/" + name.append(extension);
}

} // namespace player
