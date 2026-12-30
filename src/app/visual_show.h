// The visuals on the top screen: decides in every round of the main loop whether they or the video are shown, stops the video when
// nobody sees it, carries news between the plan (core/visuals.h) and the engines (ui/visualizer.h), and remembers the choices.
#pragma once
#include "app/app.h"
#include "ui/canvas.h"
#include "ui/visualizer.h"
#include <mutex>
#include <thread>

namespace ba
{
	class VisualShow
	{
	public:
		// Make it before App::start. share: the app's files of the visuals
		VisualShow(Canvas& top, App& app, Player& player, std::shared_ptr<Speaker> speaker, const std::string& share, const std::string& dataFolder);
		~VisualShow();
		bool update(int64_t now);	// before drawTop. True: the top screen has to be drawn
		bool showing() const { return on; }
		int plate() const { return named; }		// for drawTop
		void presented() { if (drawn) visuals.presented(); }	// after the top screen was shown
		std::string report() { return visuals.report(); }
		void save();

	private:
		void load();
		void lookForFiles();		// somebody may have put the file for an engine on the card
		void takeFiles();
		Canvas& top;
		App& app;
		Player& player;
		std::string data, own;
		Visualizer visuals;
		unsigned seen = 0, planSeen = 0, turn = 0, kept = 0;
		int64_t moveUntil = 0, nameUntil = 0, helpUntil = 0, saveAt = 0;
		bool on = false, drawn = false, wasPage = false, wasWanted = false;
		int named = 0;
		std::optional<Engine> prepared;
		std::pair<bool, bool> marks{false, false};		// locked, favorite
		std::thread taking;
		std::mutex m;
		bool taken = false;
		std::vector<std::pair<Engine, std::string>> results;	// what became of the files
	};
}
