// SPDX-License-Identifier: MIT
// What the launcher asks for as it opens the player, and where a game's saves go.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace player {

// The launch data: lines of name=value (docs/plugins.md of Xtreme360). Names it doesn't know are left out.
struct Request {
	std::string rom;
	std::string back; // the launcher, to go back to
	std::string language = "en";
	uint32_t accent = 0x4CCB6C; // 0xRRGGBB
	uint32_t test_frames = 0; // test builds: plays this many frames alone, then goes back
};

Request parse_request(std::string_view data);

// The file for a game's saves, in the "saves" folder beside it. extension has its dot and 3 characters, which
// leaves room in the 42 the console's drives allow.
std::string save_path(const std::string &rom, std::string_view extension);

} // namespace player
