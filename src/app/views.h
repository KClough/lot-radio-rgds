#pragma once
#include "loading.h"
#include "app.h"
#include "ui/canvas.h"

namespace ba
{
	void setAccent(uint32_t color, uint32_t ink);	// ink: text on the color
	Color accentColor();
	Color inkColor();		// text on it
	void drawHints(Canvas& c, const std::vector<std::pair<const char*, const char*>>& list);
	void drawSoundButton(Canvas& c, const Sound& s, Rect r, bool named);
	void drawSoundPage(Canvas& c, const Sound& s);
	void drawVisualPage(Canvas& c, const App& app);
	void drawVisualName(Canvas& c, const App& app, bool help, bool low);
	void drawTyping(Canvas& c, const std::string& query, const char* empty, const KeyPad& pad);
	void drawTop(Canvas& c, const App& app, const Player& player, bool fresh, const SysInfo& sys, int plate, const Loading& loading);		// plate: 1 the name of the visual, 2 with help
	void drawBottom(Canvas& c, const App& app);
}
