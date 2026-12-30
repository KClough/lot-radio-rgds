// The page of the visuals on the bottom screen, and what the top screen says about them.
#include "views.h"
#include "ui/art.h"
#include <algorithm>

namespace ba
{
	namespace
	{
		constexpr Color Panel = rgb(0x1C1C1C), Line = rgb(0x333333), Text = rgb(0xF4F2EC), Dim = rgb(0xA6A39B), Off = rgb(0x6E6C66);

		void key(Canvas& c, const Rect& r, const char* button, const std::string& text, bool lit = false, bool can = true)
		{
			c.roundRect(r, lit ? accentColor() : Panel, 12);
			const int cy = r.y + r.h / 2, a = button ? c.width(button, Font::Small) + 8 : 0, w = std::min(c.width(text, Font::Small), r.w - a - 12);
			int x = r.x + (r.w - a - w) / 2;
			if (button) c.text(button, x, cy, Font::Small, lit ? inkColor() : can ? accentColor() : Off);
			c.text(text, x + a, cy, Font::Small, lit ? inkColor() : can ? Text : Off, Align::Left, r.w - a - 12);
		}

		void head(Canvas& c, const std::string& title, int room = 584)
		{
			c.pixels(art::back, 22, 23, accentColor());
			c.text(title, 40, 23, Font::Body, Text, Align::Left, room);
		}

		void warning(Canvas& c)
		{
			c.text("Flashing effects", 320, 40, Font::Title, Text, Align::Center);
			int y = 92;
			for (const char* s : {"Some effects flash hard, many times a second, over the whole screen. Flashing lights can cause seizures in people with photosensitive epilepsy, also in people who never had one.",
				"\"Limit flashing\" tries to leave out the effects that flash hardest. It cannot guarantee that the others do not flash. Stop watching if you feel unwell."})
			{
				for (auto& l : c.wrap(s, Font::Small, 580, 5)) { c.text(l, 30, y, Font::Small, Text); y += 26; }
				y += 14;
			}
			key(c, lay::visYes, "A", "Keep limiting", true);
			key(c, lay::visNo, "X", "Stop limiting");
			drawHints(c, {{"A", "Keep limiting"}, {"X", "Stop limiting"}, {"B", "Back"}});
		}

		void browse(Canvas& c, const VisualPage& v)
		{
			const auto& l = v.levels.back();
			head(c, l.title, 430);
			key(c, {lay::visFind.x + 26, 5, 122, 38}, "X", "Search");
			const int n = (int)l.rows.size();
			c.text(v.plan.now() && v.plan.stays() ? "On screen: " + v.cat.name(*v.plan.now()) : "", 22, 65, Font::Small, Dim, Align::Left, 596);
			c.clip(&lay::visList);
			for (int i = std::max(0, (int)(l.scroll / lay::VisRowH)); i < n; i++)
			{
				const int y = lay::visList.y + (int)(i * lay::VisRowH - l.scroll);
				if (y >= lay::visList.y + lay::visList.h) break;
				const auto& r = l.rows[i];
				if (i == l.cursor)
				{
					c.roundRect({6, y + 2, 626, lay::VisRowH - 4}, Panel, 10);
					c.fill({6, y + 12, 4, lay::VisRowH - 24}, accentColor());
				}
				const bool one = r.kind == VisualPage::Row::One, star = one && v.plan.starred(r.pick);
				c.text(r.title, 22, y + (r.sub.empty() ? 30 : 20), Font::Body, r.kind == VisualPage::Row::Shuffle ? accentColor() : Text, Align::Left, star ? 550 : 570);
				c.text(r.sub, 22, y + 43, Font::Small, Dim, Align::Left, 570);
				if (star || r.kind == VisualPage::Row::Stars) c.pixels(art::starOn, 612, y + 30, accentColor());
				else if (!one) c.pixels(art::play, 612, y + 30, Dim);
			}
			c.clip(nullptr);
			if (n * lay::VisRowH > lay::visList.h)
			{
				const int h = std::max(16, lay::visList.h * lay::visList.h / (n * lay::VisRowH)), y = (int)((lay::visList.h - h) * std::min(1.0, l.scroll / (n * lay::VisRowH - lay::visList.h)));
				c.fill({636, lay::visList.y + y, 3, h}, Line);
			}
			const bool one = n && l.rows[l.cursor].kind == VisualPage::Row::One;
			drawHints(c, {{"A", one ? "Play from here" : "Open"}, {"Y", "Favorite"}, {"X", "Search"}, {"L R", "Page"}, {"B", "Back"}});
		}
	}

	void drawVisualPage(Canvas& c, const App& app)
	{
		const VisualPage& v = app.vis;
		const Plan& p = v.plan;
		if (v.page() == VisualPage::Page::Warning) { warning(c); return; }
		if (v.page() == VisualPage::Page::Browse) { browse(c, v); return; }
		if (v.page() == VisualPage::Page::Search)
		{
			head(c, "Search the visuals", 300);
			c.text(v.query.size() < 2 ? "Two letters or more" : v.hits == 1 ? "1 visual" : std::to_string(v.hits) + " visuals", 624, 23, Font::Small, v.hits ? accentColor() : Dim, Align::Right);
			drawTyping(c, v.query, "Name, folder or engine", v.keys);
			drawHints(c, {{"A", "Type"}, {"B", v.query.empty() ? "Back" : "Delete"}, {"Y", "Space"}, {"X", "Results"}});
			return;
		}

		const auto now = p.now();
		head(c, now ? v.cat.name(*now) : "Visuals", now && p.starred(*now) ? 540 : 580);
		if (now && p.starred(*now)) c.pixels(art::starOn, 612, 23, accentColor());
		c.text(v.placeText(), 22, 65, Font::Small, p.coming() ? accentColor() : Dim, Align::Left, 596);

		key(c, lay::visKey[0], "Left", "Back", false, (bool)now);
		key(c, lay::visKey[1], "A", p.isLocked() ? "Locked" : "Lock", p.isLocked(), (bool)now);
		key(c, lay::visKey[2], "Y", "Favorite", now && p.starred(*now), (bool)now);
		key(c, lay::visKey[3], "Right", "Next", false, (bool)now);

		const auto kind = p.what().kind;
		key(c, lay::visPlays[0], nullptr, "Everything", kind == Source::Everything);
		key(c, lay::visPlays[1], nullptr, kind == Source::Only ? "Only " + p.what().title : "This group", kind == Source::Only, kind == Source::Only || p.place());
		key(c, lay::visPlays[2], nullptr, "Favorites", kind == Source::Favorites, !p.stars().empty());
		key(c, lay::visPlays[3], "X", "Browse", kind == Source::List);

		for (int i = 0; i <= Engines; i++)
		{
			const Engine e = (Engine)i;
			const Rect r = lay::visEngine(i);
			const bool on = p.engine() == e, can = v.cat.has(e) && !p.isBroken(e);
			c.roundRect(r, on ? accentColor() : Panel, 12);
			c.text(info(e).brief, r.x + r.w / 2, r.y + r.h / 2, Font::Small, on ? inkColor() : can ? Text : Off, Align::Center, r.w - 12);
		}
		const Engine e = v.asked != Engine::All ? v.asked : p.engine();
		std::string about = info(e).about;
		auto note = v.notes.find(e);
		if (!v.cat.has(e)) about = note != v.notes.end() ? note->second : std::string("Needs ") + info(e).file + " in " + v.folder;
		c.text(about, 320, 387, Font::Small, Dim, Align::Center, 616);
		key(c, lay::visFlash, "Select", v.flashText());
		drawHints(c, {{"Hold Left Right", "Group"}, {"Up Down", "Engine"}, {"L R", "What plays"}, {"B", "Back"}});
	}

	// The name of a visual for some seconds after a change; the first time with what the buttons do
	void drawVisualName(Canvas& c, const App& app, bool help, bool low)
	{
		const VisualPage& v = app.vis;
		const auto now = v.plan.now();
		if (!now) return;
		std::string name = v.cat.name(*now), place = v.placeText();
		const bool star = v.plan.starred(*now), locked = v.plan.isLocked();
		if (locked) place = "Locked · " + place;
		const int w = std::min(612, std::max(c.width(name, Font::Body) + (star ? 30 : 0), c.width(place, Font::Small)) + 32), y = low ? 412 : 352;
		c.roundRect({14, y, w, 58}, rgb(0x0B0B0B, 200), 12);
		int x = 30;
		if (star) { c.pixels(art::starOn, 40, y + 20, accentColor()); x += 28; }
		c.text(name, x, y + 20, Font::Body, Text, Align::Left, w - (x - 14) - 14);
		c.text(place, 30, y + 43, Font::Small, locked ? accentColor() : Dim, Align::Left, w - 30);
		if (!help) return;
		c.roundRect({14, 74, 420, 92}, rgb(0x0B0B0B, 200), 12);
		int line = 95;
		for (auto& h : {std::pair<const char*, const char*>{"R2", "Another one"}, {"Hold R2", "Engines, groups, favorites, lock"}, {"", "Visuals can flash"}})
		{
			int a = *h.first ? c.text(h.first, 30, line, Font::Small, accentColor()) + 8 : 0;
			c.text(h.second, 30 + a, line, Font::Small, Text);
			line += 25;
		}
	}
}
