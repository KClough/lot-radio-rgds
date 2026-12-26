// The accent color picked in BananaOS's settings, by the menu's own rules: a theme's shade comes before the named color.
#pragma once
#include <cstdint>
#include <string>

namespace ba
{
	struct Accent { uint32_t color = 0xF0B429, ink = 0x17161C; };	// ink: text on the color

	// settings: settings.conf. Themes are in themes/ next to it, or in the system's folder
	Accent readAccent(const std::string& settings, const std::string& systemThemes = "/usr/share/banana/themes");
}
