// SPDX-License-Identifier: MIT
#include "menu.h"

#include <cstring>

#include "imgui.h"

extern "C" const unsigned char asset_title_font[], asset_title_font_end[], asset_text_font[], asset_text_font_end[];

namespace player {
namespace {

constexpr uint16_t UP = 0x0001, DOWN = 0x0002, START = 0x0010, A = 0x1000, B = 0x2000;
constexpr float NOTICE_SECONDS = 3;

struct Words {
	const char *key, *english, *portuguese;
};

constexpr Words WORDS[] = {
	{ "continue", "Continue", "Continuar" },
	{ "save", "Save state", "Salvar estado" },
	{ "load", "Load state", "Carregar estado" },
	{ "disc", "Next disc", "Próximo disco" },
	{ "disc_in", "Disc changed", "Disco trocado" },
	{ "reset", "Restart game", "Reiniciar jogo" },
	{ "leave", "Back to Xtreme360", "Voltar ao Xtreme360" },
	{ "hold", "Hold RT to speed up", "Segure RT para acelerar" },
	{ "open", "Press both sticks in for the menu", "Aperte os dois analógicos para abrir o menu" },
	{ "saved", "State saved", "Estado salvo" },
	{ "loaded", "State loaded", "Estado carregado" },
	{ "no_state", "No saved state for this game", "Nenhum estado salvo deste jogo" },
	{ "not_saved", "The save couldn't be written", "Não deu para gravar o save" },
	{ "failed", "This game couldn't be opened", "Não deu para abrir este jogo" },
	{ "failed_note", "The file may be damaged or of a kind that isn't supported. Press B to go back.",
		"O arquivo pode estar com defeito ou ser de um tipo sem suporte. Aperte B para voltar." },
};

ImU32 color(uint32_t rgb, float alpha = 1)
{
	return IM_COL32(rgb >> 16 & 0xFF, rgb >> 8 & 0xFF, rgb & 0xFF, static_cast<int>(alpha * 255));
}

ImFont *load(const unsigned char *begin, const unsigned char *end)
{
	ImFontConfig config;
	config.FontDataOwnedByAtlas = false;
	return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<unsigned char *>(begin), static_cast<int>(end - begin), 32, &config);
}

} // namespace

Menu::Menu(const std::string &language, uint32_t accent, const std::string &title)
	: portuguese_(language.starts_with("pt")), accent_(accent), title_(title), title_font_(load(asset_title_font, asset_title_font_end)),
	  text_font_(load(asset_text_font, asset_text_font_end))
{
	offer(false, true);
}

void Menu::offer(bool discs, bool speed)
{
	lines_ = { { "continue", Choice::Continue }, { "save", Choice::SaveState }, { "load", Choice::LoadState } };
	if (discs)
		lines_.push_back({ "disc", Choice::Disc });
	lines_.push_back({ "reset", Choice::Reset });
	lines_.push_back({ "leave", Choice::Leave });
	speed_ = speed;
}

const char *Menu::text(const char *key) const
{
	for (const Words &words : WORDS) {
		if (!strcmp(words.key, key))
			return portuguese_ ? words.portuguese : words.english;
	}
	return key;
}

void Menu::show(bool open)
{
	open_ = open;
	line_ = 0;
}

void Menu::fail() { failed_ = true; }

void Menu::notice(const char *key)
{
	notice_ = key;
	notice_left_ = NOTICE_SECONDS;
}

Choice Menu::update(uint16_t pressed, float seconds)
{
	notice_left_ = notice_left_ > seconds ? notice_left_ - seconds : 0;
	if (failed_)
		return pressed & (A | B | START) ? Choice::Leave : Choice::None;
	if (!open_)
		return Choice::None;
	if (pressed & UP)
		line_ = (line_ + lines_.size() - 1) % lines_.size();
	if (pressed & DOWN)
		line_ = (line_ + 1) % lines_.size();
	if (pressed & (B | START))
		return Choice::Continue;
	return pressed & A ? lines_[line_].choice : Choice::None;
}

void Menu::draw(ImDrawList &list, float height) const
{
	// Laid out for 1280x720.
	const float unit = height / 720;
	const auto at = [unit](float x, float y) { return ImVec2(x * unit, y * unit); };
	const auto write = [&](ImFont *font, float size, float x, float y, ImU32 ink, const char *what, float wrap = 0) {
		list.AddText(font, size * unit, at(x, y), ink, what, nullptr, wrap * unit);
	};
	constexpr uint32_t GROUND = 0x151918, SURFACE = 0x222827, INK = 0xF3F5F4, DIM = 0xA9B3B0;
	if (failed_) {
		list.AddRectFilled(at(0, 0), at(1280, 720), color(GROUND));
		write(title_font_, 40, 320, 280, color(INK), text("failed"));
		write(text_font_, 22, 320, 340, color(DIM), text("failed_note"), 640);
		return;
	}
	if (open_) {
		list.AddRectFilled(at(0, 0), at(1280, 720), IM_COL32(0, 0, 0, 150));
		list.AddRectFilled(at(0, 0), at(420, 720), color(GROUND));
		list.PushClipRect(at(0, 0), at(396, 720), true);
		write(title_font_, 30, 48, 56, color(INK), title_.c_str());
		list.PopClipRect();
		const uint32_t light = (accent_ >> 16 & 0xFF) * 3 + (accent_ >> 8 & 0xFF) * 6 + (accent_ & 0xFF);
		for (size_t i = 0; i < lines_.size(); i++) {
			const float y = 124 + static_cast<float>(i) * 66;
			const bool here = i == line_;
			list.AddRectFilled(at(48, y), at(372, y + 56), color(here ? accent_ : SURFACE), 10 * unit);
			write(text_font_, 22, 68, y + 15, color(here && light > 1280 ? GROUND : INK), text(lines_[i].key));
		}
		if (speed_)
			write(text_font_, 18, 48, 640, color(DIM), text("hold"));
	}
	if (notice_left_ > 0) {
		const char *const what = text(notice_);
		const float width = text_font_->CalcTextSizeA(22 * unit, 10000, 0, what).x / unit;
		const float alpha = notice_left_ < 0.3f ? notice_left_ / 0.3f : 1, left = 640 - width / 2;
		list.AddRectFilled(at(left - 24, 620), at(left + width + 24, 668), color(GROUND, 0.9f * alpha), 24 * unit);
		write(text_font_, 22, left, 631, color(INK, alpha), what);
	}
}

} // namespace player
