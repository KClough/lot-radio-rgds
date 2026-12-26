// The MilkDrop visuals on the top screen: decides in every round of the main loop whether they or the video are shown, stops the
// video when nobody sees it, and remembers the choice. All that main.cpp needs of them.
#pragma once
#include "app/app.h"
#include "ui/canvas.h"
#include "ui/visualizer.h"

namespace ba
{
	class VisualShow
	{
	public:
		// Make it before App::start
		VisualShow(Canvas& top, App& app, Player& player, std::shared_ptr<Speaker> speaker, const std::string& presets, const std::string& dataFolder);
		bool update(int64_t now);	// before drawTop. True: the top screen has to be drawn
		bool showing() const { return on; }
		void presented() { if (drawn) visuals.presented(); }	// after the top screen was shown

	private:
		void save() const;
		Canvas& top;
		App& app;
		Player& player;
		std::string file;
		Visualizer visuals;
		unsigned seen = 0, skipped = 0;
		int64_t moveUntil = 0;
		bool on = false, drawn = false;
	};
}
