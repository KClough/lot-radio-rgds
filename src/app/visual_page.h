// The page of the visuals on the bottom screen: engines, groups, favorites, the lock, everything to look through. Draws nothing
#pragma once
#include "core/input.h"
#include "core/keys.h"
#include "core/layout.h"
#include "core/visuals.h"
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace ba
{
	namespace lay
	{
		constexpr Rect visBack{0, 0, 96, 48}, visKey[4] = {{8, 88, 150, 54}, {166, 88, 150, 54}, {324, 88, 150, 54}, {482, 88, 150, 54}};		// back, lock, favorite, next
		constexpr Rect visPlays[4] = {{8, 152, 150, 40}, {166, 152, 150, 40}, {324, 152, 150, 40}, {482, 152, 150, 40}};		// everything, only this group, favorites, browse
		constexpr Rect visFlash{8, 402, 624, 38}, visList{0, 82, 640, 360}, visFind{484, 0, 156, 48};
		constexpr int VisRowH = 60;
		constexpr Rect visYes{70, 300, 240, 64}, visNo{330, 300, 240, 64};
		constexpr Rect visEngine(int i) { return {8 + i % 3 * 211, 204 + i / 3 * 58, 202, 50}; }
	}

	class VisualPage
	{
	public:
		enum class Page { Shut, Main, Browse, Search, Warning };
		VisualPage() : plan(cat) {}
		Catalogue cat;
		Plan plan;

		Page page() const { return at; }
		bool shown() const { return at != Page::Shut; }
		void open();
		void shut();
		void button(Btn b, int64_t now, bool repeat);
		void release(Btn b, int64_t now);
		void touch(Touch t, int x, int y, int64_t now);
		bool tick(int64_t now);			// true: something to draw has changed
		void letGo() { holding = 0; drag = Drag::None; fling = 0; }

		// Browse. A level is a list of rows; the last one can be seen
		struct Row { enum Kind { Stars, Of, Group, Shuffle, One } kind; std::string title, sub; Source source; Pick pick; };
		struct Level { std::string title; std::vector<Row> rows; int cursor = 0; double scroll = 0; Source source; };
		std::vector<Level> levels;
		std::string query;				// Search
		int hits = 0;
		KeyPad keys;

		std::string flashText() const { return cat.limit ? "Limit flashing: On" : "Limit flashing: Off"; }
		std::string placeText() const;	// the line below the name
		std::map<Engine, std::string> notes;		// what became of a file that was added
		std::string folder;				// where such files go, in words
		Engine asked = Engine::All;		// an engine without its file was chosen: the page tells what it needs

	private:
		enum class Drag { None, Press, List } drag = Drag::None;
		static constexpr int64_t HoldMs = 600, AgainMs = 800, LookMs = 450;
		void press(int i);				// one of the four large keys
		void plays(int i);
		void engine(int i);
		void flash();
		void enter(const Source& s, const std::string& title);
		void activate();
		void move(int d);
		void fit();
		void type(int k);
		void results();
		void browse();
		Page at = Page::Shut;
		int64_t holding = 0, again = 0, look = 0, moveAt = 0, flingAt = 0;
		Btn held = Btn::None;
		int way = 0;
		int downX = 0, downY = 0, lastY = 0;
		double fling = 0;
	};
}
