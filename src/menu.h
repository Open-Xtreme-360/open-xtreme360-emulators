// SPDX-License-Identifier: MIT
// What the player shows over a game: the pause menu and short notices.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct ImDrawList;
struct ImFont;

namespace player {

enum class Choice { None, Continue, SaveState, LoadState, Disc, Reset, Leave };

class Menu {
public:
	Menu(const std::string &language, uint32_t accent, const std::string &title);

	// What only some games have.
	void offer(bool discs, bool speed);
	bool open() const { return open_; }
	void show(bool open);
	// Only the error shows, with the way out.
	void fail();
	void notice(const char *key);
	bool anything() const { return open_ || failed_ || notice_left_ > 0; }

	// Buttons pressed since the last frame, as INPUT_GAMEPAD_ has them.
	Choice update(uint16_t pressed, float seconds);
	void draw(ImDrawList &list, float height) const;

private:
	const char *text(const char *key) const;

	bool portuguese_;
	uint32_t accent_;
	std::string title_;
	bool open_ = false, failed_ = false;
	struct Line {
		const char *key;
		Choice choice;
	};
	std::vector<Line> lines_;
	bool speed_ = true;
	size_t line_ = 0;
	const char *notice_ = "";
	float notice_left_ = 0;
	ImFont *title_font_, *text_font_;
};

} // namespace player
