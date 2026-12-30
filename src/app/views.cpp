#include "views.h"
#include "core/text.h"
#include "ui/art.h"
#include <algorithm>
#include <ctime>

namespace ba
{
	namespace
	{
		constexpr Color Back = rgb(0x0B0B0B), Panel = rgb(0x1C1C1C), Line = rgb(0x333333), Text = rgb(0xF4F2EC), Dim = rgb(0xA6A39B), Red = rgb(0xFF5A4F);

		Color Accent = rgb(0xF0B429), Ink = rgb(0x17161C);

		std::string join(const std::string& a, const std::string& b, const char* sep) { return a.empty() ? b : b.empty() ? a : a + sep + b; }
		std::string trackName(const Track& t) { return join(t.artist, t.title, " - "); }

		void pauseSign(Canvas& c, int cx, int cy, Color col)
		{
			c.fill({cx - 9, cy - 11, 6, 22}, col);
			c.fill({cx + 3, cy - 11, 6, 22}, col);
		}

		void trashSign(Canvas& c, int cx, int cy, Color col, Color back)
		{
			c.fill({cx - 3, cy - 11, 6, 2}, col);
			c.roundRect({cx - 10, cy - 8, 20, 3}, col, 1);
			c.roundRect({cx - 8, cy - 3, 16, 15}, col, 3);
			c.fill({cx - 8, cy - 3, 16, 4}, col);
			for (int x : {-4, 0, 4}) c.fill({cx + x - 1, cy, 2, 9}, back);
		}

		// The key that starts, pauses or stops
		void transport(Canvas& c, const App& app, int cx, int cy, Color col)
		{
			bool on = app.state == State::Playing || app.state == State::Connecting || app.state == State::Waiting;
			if (!on) c.pixels(art::play, cx + 1, cy, col);
			else if (app.isLive) c.pixels(art::stop, cx, cy, col);
			else pauseSign(c, cx, cy, col);
		}

		void hints(Canvas& c, const std::vector<std::pair<const char*, const char*>>& list)
		{
			c.fill(lay::hints, Back);
			int w = 0, cy = lay::hints.y + 17;
			for (auto& h : list) w += c.width(h.first, Font::Small) + 5 + c.width(h.second, Font::Small);
			int gap = list.size() > 1 ? std::min(26, (616 - w) / (int)(list.size() - 1)) : 0, x = 12;
			for (auto& h : list)
			{
				x += c.text(h.first, x, cy, Font::Small, Accent) + 5;
				x += c.text(h.second, x, cy, Font::Small, Dim) + gap;
			}
		}

		const char* const TabNames[Tabs] = {"", "Live", "Sets", "Shows", "Artists", "Calendar", "Search"};

		void tabs(Canvas& c, const App& app)
		{
			for (int i = 0; i < Tabs; i++)
			{
				const Rect& r = lay::tab[i];
				bool on = (int)app.tab == i;
				if (i == (int)Tab::Mine) c.pixels(art::starOn, r.x + r.w / 2, 23, on ? Text : Dim);
				else if (i == (int)Tab::Search) c.pixels(art::glass, r.x + r.w / 2, 23, on ? Text : Dim);
				else c.text(TabNames[i], r.x + r.w / 2, 23, Font::Body, on ? Text : Dim, Align::Center);
				if (on) c.fill({r.x + 10, 44, r.w - 20, 4}, Accent);
			}
		}

		std::string number(int n)
		{
			std::string s = std::to_string(n);
			for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert(i, ",");
			return s;
		}

		std::string count(int n, const char* what) { return number(n) + " " + what + (n == 1 ? "" : "s"); }

		constexpr int HeadY = lay::head.y + 18;

		// How far the view is in a list of n rows
		void scrollBar(Canvas& c, double scroll, int n)
		{
			double all = (double)n * lay::RowH;
			if (all <= lay::list.h) return;
			int h = std::max(16, (int)(lay::list.h * lay::list.h / all)), y = (int)((lay::list.h - h) * std::min(1.0, scroll / std::max(1.0, all - lay::list.h)));
			c.fill({636, lay::list.y + y, 3, h}, Line);
		}

		enum class Mark { None, Star, Check };

		// One row: false when it is below the list. part: how much of a set was heard, 0 to 1
		bool row(Canvas& c, const Rows& r, int i, const std::string& name, const std::string& sub, Color col, int w = 628, Mark mark = Mark::None, double part = 0, bool trash = false)
		{
			int y = lay::list.y + (int)(i * lay::RowH - r.scroll);
			if (y >= lay::list.y + lay::list.h) return false;
			if (i == r.cursor)
			{
				c.roundRect({6, y + 2, w, lay::RowH - 4}, Panel, 10);
				c.fill({6, y + 12, 4, lay::RowH - 24}, Accent);
			}
			if (trash)
			{
				trashSign(c, 640 - lay::TrashW / 2, y + 30, Dim, i == r.cursor ? Panel : Back);
				w -= lay::TrashW - 12;
			}
			int room = w - 32 - (mark == Mark::None ? 0 : 34);
			c.text(name, 22, y + (sub.empty() ? 30 : 20), Font::Body, col, Align::Left, room);
			c.text(sub, 22, y + 43, Font::Small, Dim, Align::Left, room);
			if (part > 0)
			{
				c.fill({22, y + 55, w - 32, 2}, Line);
				c.fill({22, y + 55, std::max(2, (int)((w - 32) * std::min(1.0, part))), 2}, Accent);
			}
			if (mark == Mark::Star) c.pixels(art::starOn, w - 18, y + 30, Accent);
			else if (mark == Mark::Check) c.pixels(art::check, w - 18, y + 30, Dim);
			return true;
		}

		// Instead of rows, or after the last one
		void listNote(Canvas& c, const Rows& r, int n, Err err, const std::string& other)
		{
			std::string s = err != Err::None ? std::string(errText(err)) + "  Press A to try again." : other;
			c.text(s, 320, n ? lay::list.y + (int)(n * lay::RowH - r.scroll) + 30 : 220, Font::Small, err != Err::None ? Red : Dim, Align::Center, 610);
		}

		void mini(Canvas& c, const App& app, int64_t clock)
		{
			c.fill(lay::mini, Panel);
			c.text(app.nowTitle(clock), 16, lay::mini.y + 21, Font::Body, Text, Align::Left, 530);
			std::string sub = app.stateText();
			if (app.isLive) sub = join("Live", sub, " · ");
			else sub = join(clockText(app.position()) + " / " + clockText(app.length()), sub, " · ");
			c.text(sub, 16, lay::mini.y + 46, Font::Small, app.state == State::Failed ? Red : Dim, Align::Left, 530);
			c.roundRect(lay::miniKey, Accent, 12);
			transport(c, app, lay::miniKey.x + lay::miniKey.w / 2, lay::miniKey.y + lay::miniKey.h / 2, Ink);
		}

		// The set to go on with after Live. Its key is quieter than Stop, which belongs to what is on
		void waitingBar(Canvas& c, const Heard& h)
		{
			c.fill(lay::mini, Panel);
			c.text(h.set.title, 16, lay::mini.y + 21, Font::Body, Text, Align::Left, 470);
			std::string left = lengthText(h.set.length - h.pos);
			c.text("Continue at " + clockText(h.pos) + (left.empty() ? "" : " · " + left + " left"), 16, lay::mini.y + 46, Font::Small, Dim, Align::Left, 470);
			trashSign(c, lay::miniTrash.x + lay::miniTrash.w / 2, lay::miniTrash.y + lay::miniTrash.h / 2, Dim, Panel);
			c.roundRect(lay::miniKey, Line, 12);
			c.pixels(art::play, lay::miniKey.x + lay::miniKey.w / 2, lay::miniKey.y + lay::miniKey.h / 2, Accent);
		}

		// Today, yesterday, or Dec 22
		std::string dayAgo(int64_t at, int64_t clock)
		{
			time_t t = at, n = clock, y = clock - 24 * 3600;
			struct tm a, b;
			char s[32];
			localtime_r(&t, &a);
			if (localtime_r(&n, &b); a.tm_year == b.tm_year && a.tm_yday == b.tm_yday) return "today";
			if (localtime_r(&y, &b); a.tm_year == b.tm_year && a.tm_yday == b.tm_yday) return "yesterday";
			strftime(s, sizeof s, "%b %e", &a);
			std::string r = s;
			if (size_t p = r.find("  "); p != std::string::npos) r.erase(p, 1);
			return r;
		}

		void mineHead(Canvas& c, const App& app)
		{
			const char* const kinds[] = {"Recent", "Sets", "Shows", "Artists"};
			for (int i = 0; i < 4; i++)
			{
				const Rect& r = lay::mine[i];
				int n = i < 2 ? app.mineSets[i].total : app.mineNames[i - 2].total;
				c.text(std::string(kinds[i]) + " " + number(n), r.x + r.w / 2, HeadY, Font::Small, i == app.mine ? Accent : Dim, Align::Center);
				if (i == app.mine) c.fill({r.x + 8, r.y + 31, r.w - 16, 2}, Accent);
			}
		}

		void mineEmpty(Canvas& c, int kind)
		{
			const char* const text[4][3] = {
				{"Nothing heard yet", "Sets you play for 30 seconds are kept here,", "with the place where you left off"},
				{"No favorite sets yet", "Hold A or your finger on a set,", "or tap the star while it plays"},
				{"No favorite shows yet", "In Shows, hold A or your finger on a name,", "or tap the star at the top of its page"},
				{"No favorite artists yet", "In Artists, hold A or your finger on a name,", "or tap the star at the top of its page"}};
			c.text(text[kind][0], 320, 196, Font::Body, Text, Align::Center);
			c.text(text[kind][1], 320, 232, Font::Small, Dim, Align::Center);
			c.text(text[kind][2], 320, 256, Font::Small, Dim, Align::Center);
		}

		void menuView(Canvas& c, const App& app)
		{
			if (app.askClear)
			{
				c.text("Clear Recent?", 320, 160, Font::Title, Text, Align::Center);
				c.text("Forgets " + count(app.mineSets[0].total, "set") + " and where you left off. Favorites stay", 320, 204, Font::Small, Dim, Align::Center, 610);
				c.roundRect(lay::yes, Panel, 14);
				c.text("Clear", lay::yes.x + lay::yes.w / 2, lay::yes.y + 30, Font::Body, Text, Align::Center);
				c.roundRect(lay::no, Accent, 14);
				c.text("Keep", lay::no.x + lay::no.w / 2, lay::no.y + 30, Font::Body, Ink, Align::Center);
				hints(c, {{"X", "Clear"}, {"A", "Keep"}, {"B", "Keep"}});
				return;
			}
			const Set& s = app.menuSet;
			c.pixels(art::back, 22, 23, Accent);
			c.text(s.title, 40, 23, Font::Body, Text, Align::Left, 580);
			c.text(join(join(s.when, lengthText(s.length), " · "), s.tracks.empty() ? "" : count((int)s.tracks.size(), "track"), " · "), 22, 62, Font::Small, Dim, Align::Left, 600);
			auto acts = app.menuActs();
			Rows r;
			r.cursor = std::min(app.menuCursor, (int)acts.size() - 1);
			for (int i = 0; i < (int)acts.size(); i++)
			{
				using Act = App::Act;
				bool star = acts[i] == Act::StarSet || acts[i] == Act::StarShow, on = acts[i] == Act::StarSet ? app.library.has(s.id) : star && app.library.has(Kind::Show, s.showKey);
				const char* const names[] = {"Favorite this set", "Favorite the show", "Show", "Artist", "Play from the start", "Remove from Recent", "Clear all of Recent..."};
				std::string sub[] = {"", s.show, s.show, s.artistKeys.empty() ? "" : shown(s.artistKeys[0]), "Now at " + clockText(app.menuPlace()), "Forgets where you left off", "Asks first"};
				int h = app.menuRow(), y = lay::list.y + i * h;
				if (h == lay::RowH) row(c, r, i, names[(int)acts[i]], sub[(int)acts[i]], Text);
				else		// one line each
				{
					if (i == r.cursor) { c.roundRect({6, y + 2, 628, h - 4}, Panel, 10); c.fill({6, y + 10, 4, h - 20}, Accent); }
					int w = c.text(names[(int)acts[i]], 22, y + h / 2, Font::Body, Text);
					c.text(sub[(int)acts[i]], 588, y + h / 2, Font::Small, Dim, Align::Right, 540 - w);
				}
				if (star) c.pixels(on ? art::starOn : art::starOff, 610, y + h / 2, on ? Accent : Dim);
				else if (acts[i] == Act::OpenShow || acts[i] == Act::OpenArtist) c.pixels(art::play, 610, y + h / 2, Dim);
			}
			hints(c, {{"A", "Choose"}, {"B", "Back"}});
		}

		// The words, and how much there is of each kind
		void searchHead(Canvas& c, const App& app)
		{
			if (!app.typing) c.text("\"" + trim(app.query) + "\"", 22, HeadY, Font::Body, Text, Align::Left, lay::words.w - 30);
			const char* const kinds[] = {"Sets", "Shows", "Artists"};
			for (int i = 0; i < 3; i++)
			{
				const Rect& r = lay::scope[i];
				bool on = app.scope == i, known = i ? app.hits[i - 1].tag && !app.hits[i - 1].loading && app.hits[i - 1].err == Err::None : app.found.asked && !app.found.loading && app.found.err == Err::None;
				if (!i && !app.found.sets.empty()) known = true;
				c.text(std::string(kinds[i]) + (known ? " " + number(i ? app.hits[i - 1].total : app.found.total) : ""), r.x + r.w / 2, HeadY, Font::Small, on ? Accent : Dim, Align::Center);
				if (on) c.fill({r.x + 8, r.y + 31, r.w - 16, 2}, Accent);
			}
		}

		void keyboard(Canvas& c, const App& app)
		{
			searchHead(c, app);
			c.text("Search", 22, HeadY, Font::Body, Dim);
			drawTyping(c, app.query, "Name, show, artist or track", app.pad);
		}

		// Staff picks only, or everything
		void picksKey(Canvas& c, const Rect& r, const char* name, bool on)
		{
			c.text(name, r.x + r.w / 2, HeadY, Font::Small, on ? Accent : Dim, Align::Center);
			if (on) c.fill({r.x + 8, r.y + 31, r.w - 16, 2}, Accent);
		}

		void setsView(Canvas& c, const App& app, const SetList& l)
		{
			bool mine = l.kind == Kind::Mine, log = mine && !app.mine;
			if (l.kind == Kind::Search) searchHead(c, app);
			else if (mine) mineHead(c, app);
			else
			{
			bool page = l.kind != Kind::All;
			std::string n = l.total ? count(l.total, "set") : "", order = l.newest ? "Newest" : "Oldest";
			c.text(page ? order : order + " first", 624, HeadY, Font::Small, Dim, Align::Right);
			picksKey(c, page ? lay::pagePicks : lay::picks, page ? "Picks" : "Staff picks", l.picks);
			if (!page) c.text(n, 22, HeadY, Font::Small, Dim);
			else
			{
				c.pixels(art::back, 22, HeadY, Accent);
				bool star = app.library.has(l.kind, l.key);
				c.pixels(star ? art::starOn : art::starOff, lay::star.x + lay::star.w / 2, HeadY, star ? Accent : Text);
				int room = lay::star.x - 40, w = n.empty() ? 0 : c.width(n, Font::Small) + 14;
				w = c.text(l.title, 40, HeadY, Font::Body, Text, Align::Left, room - w);
				c.text(n, 40 + w + 14, HeadY, Font::Small, Dim);
			}
			}
			c.clip(&lay::list);
			int size = (int)l.sets.size();
			for (int i = std::max(0, (int)(l.scroll / lay::RowH)); i < size; i++)
			{
				const Set& s = l.sets[i];
				bool on = !app.isLive && app.current.id == s.id && app.active();
				std::string sub = join(join(s.when, lengthText(s.length), " · "), s.tracks.empty() ? "" : count((int)s.tracks.size(), "track"), " · ");
				if (s.url.empty()) sub = join(s.when, "not available yet", " · ");
				const Heard* h = app.library.find(s.id);
				double part = h && !h->done && s.length > 0 ? h->pos / s.length : 0;
				if (h && !h->done && h->set.length > 0) part = h->pos / h->set.length;
				Mark mark = app.library.has(s.id) ? Mark::Star : log && h && h->done ? Mark::Check : Mark::None;
				Color col = s.url.empty() || (log && h && h->done) ? Dim : Text;
				if (log && h)
				{
					std::string left = h->done ? "Heard" : lengthText(h->set.length - h->pos);
					sub = join(left.empty() || h->done ? left : left + " left", dayAgo(h->at, time(nullptr)), " · ");
				}
				if (app.gone(i)) { sub = "Removed · A puts it back"; col = Dim; part = 0; mark = Mark::None; }
				else if (on) col = Accent;
				if (!row(c, l, i, s.title, sub, col, 628, mark, part, log && !app.gone(i))) break;
			}
			if (mine) { if (!size) mineEmpty(c, app.mine); }
			else listNote(c, l, size, l.err, l.loading ? (l.kind == Kind::Search && !size ? "Searching..." : "Loading sets...") : size ? "" : l.kind == Kind::Search ? "Nothing found" : l.picks ? "No staff picks" : "No recordings yet");
			c.clip(nullptr);
			scrollBar(c, l.scroll, std::max(l.total, size));
		}

		void namesView(Canvas& c, const App& app)
		{
			bool artists = app.tab == Tab::Artists, picks = app.tab == Tab::Shows && app.showPicks;
			const NameList& l = app.nameList();
			int size = (int)l.names.size();
			bool mine = app.tab == Tab::Mine, search = app.tab == Tab::Search || mine;
			if (mine) mineHead(c, app);
			else if (search) searchHead(c, app);
			else if (size) c.text(count(size, artists ? "artist" : "show"), 22, HeadY, Font::Small, Dim);
			if (app.tab == Tab::Shows) picksKey(c, lay::picks, "Staff picks", picks);
			if (l.loading && size && !search) c.text("Loading more...", 624, HeadY, Font::Small, Dim, Align::Right);
			c.clip(&lay::list);
			for (int i = std::max(0, (int)(l.scroll / lay::RowH)); i < size; i++)
			{
				const Name& n = l.names[i];
				bool gone = app.gone(i);
				Mark mark = !gone && app.library.has(app.kindOfNames(), n.key) ? Mark::Star : Mark::None;
				if (!row(c, l, i, n.name, gone ? "Removed · A puts it back" : join(picks ? count(n.picks, "staff pick") : n.sets ? count(n.sets, "set") : "", n.note, " · "), gone ? Dim : Text, search ? 628 : 590, mark)) break;
			}
			if (mine) { if (!size) mineEmpty(c, app.mine); }
			else listNote(c, l, size, l.err, l.loading && !size ? (search ? "Searching..." : "Loading...") : search && !size ? "Nothing found" : "");
			c.clip(nullptr);
			if (search) scrollBar(c, l.scroll, size);
			if (!size || search) return;
			// The letters at the side: every second one is written, a finger finds them all
			int at = app.letter >= 0 ? app.letter : letterOf(l.names[std::min(size - 1, l.cursor)].name);
			for (int i = 0; i < 27; i += 2)
			{
				std::string s(1, i ? (char)('A' + i - 1) : '#');
				c.text(s, 640 - lay::IndexW / 2, lay::list.y + (2 * i + 1) * lay::list.h / 54 + (i ? 0 : 3), Font::Small, i == at || i + 1 == at ? Accent : Dim, Align::Center);
			}
			if (app.letter < 0) return;
			c.roundRect({270, 180, 100, 100}, Accent, 16);
			c.text(app.letter ? std::string(1, (char)('A' + app.letter - 1)) : "#", 320, 230, Font::Title, Ink, Align::Center);
		}

		void calendarView(Canvas& c, const App& app, int64_t clock)
		{
			auto list = app.daySlots();
			c.pixels(art::back, 22, HeadY, Accent);
			c.pixels(art::play, 618, HeadY, Accent);
			std::string d = dayText(app.day);
			if (app.day == app.today(clock)) d = "Today, " + d;
			c.text(d, 320, HeadY, Font::Body, Text, Align::Center);
			c.clip(&lay::list);
			for (int i = std::max(0, (int)(app.calendar.scroll / lay::RowH)); i < (int)list.size(); i++)
			{
				const Slot& s = *list[i];
				bool on = s.start <= clock && clock < s.end;
				if (!row(c, app.calendar, i, s.name, join(s.when, on ? "on air now" : "", " · "), on ? Accent : s.end <= clock ? Dim : Text)) break;
			}
			if (list.empty()) listNote(c, app.calendar, 0, Err::None, app.liveKnown ? "Nothing planned" : "Loading...");
			c.clip(nullptr);
			scrollBar(c, app.calendar.scroll, (int)list.size());
		}

		void slotView(Canvas& c, const App& app)
		{
			const Slot& s = app.slot;
			c.pixels(art::back, 22, HeadY, Accent);
			c.text("Calendar", 40, HeadY, Font::Body, Text);
			c.text("New York time", 624, HeadY, Font::Small, Dim, Align::Right);
			c.text(s.name, 320, 112, Font::Title, Text, Align::Center, 600);
			c.text(join(dayText(s.day), s.when, " · "), 320, 146, Font::Small, Accent, Align::Center, 600);
			int y = 180, most = 370;
			for (size_t p = 0; p < s.about.size() && y <= most;)
			{
				size_t e = std::min(s.about.size(), s.about.find('\n', p));
				for (auto& line : c.wrap(s.about.substr(p, e - p), Font::Small, 596, (most - y) / 22 + 1)) { c.text(line, 22, y, Font::Small, Text, Align::Left, 600); y += 22; }
				y += 6;
				p = e + 1;
			}
			if (s.about.empty()) c.text("No description", 320, 220, Font::Small, Dim, Align::Center);
		}

		// Each key shows its button and what it does
		void visualKeys(Canvas& c, const App& app, const Rect* r)
		{
			if (!app.visualsOk || !app.active()) return;
			const char* const name[] = {"L2", "R2", "Y", "Hold R2"};
			const char* const what[] = {app.visuals ? "Video" : "Visuals", "Next", app.visualFull ? "Small" : "Fill", "More"};
			for (int i = 0; i < (app.visuals ? 4 : 1); i++)
			{
				if (!r[i].w) continue;
				if (i == 3) { c.roundRect(r[i], Panel, 12); c.text("More", r[i].x + r[i].w / 2, r[i].y + r[i].h / 2, Font::Small, Text, Align::Center); continue; }
				int cx = r[i].x + r[i].w / 2, cy = r[i].y + r[i].h / 2;
				c.roundRect(r[i], Panel, 12);
				if (r[i].h > 50 && r[i].w < 120)		// one above the other
				{
					c.text(name[i], cx, cy - 11, Font::Small, Accent, Align::Center);
					c.text(what[i], cx, cy + 11, Font::Small, Text, Align::Center);
					continue;
				}
				int w = c.width(name[i], Font::Small) + 8, x = cx - (w + c.width(what[i], Font::Small)) / 2;
				c.text(name[i], x, cy, Font::Small, Accent);
				c.text(what[i], x + w, cy, Font::Small, Text);
			}
		}

		void liveView(Canvas& c, const App& app, int64_t clock)
		{
			const Slot* now = app.onAir(clock);
			c.text("On air now", 320, 76, Font::Small, Accent, Align::Center);
			c.text(now ? now->name : app.liveKnown ? "Live from Brooklyn" : "The Lot Radio", 320, 108, Font::Title, Text, Align::Center, 600);
			std::string sub = now ? now->when : "";
			if (now && now->when != "All day") sub += " in New York";
			if (app.isLive && app.state != State::Stopped && !app.stateText().empty()) sub = app.stateText();
			c.text(sub, 320, 142, Font::Small, app.isLive && app.state == State::Failed ? Red : Dim, Align::Center, 600);
			c.roundRect(lay::livePlay, Accent, 14);
			bool on = app.isLive && app.active();
			int cy = lay::livePlay.y + lay::livePlay.h / 2;
			c.pixels(on ? art::stop : art::play, 280, cy, Ink);
			c.text(on ? "Stop" : "Play", 306, cy, Font::Body, Ink);
			visualKeys(c, app, app.visuals ? lay::visualLive : &lay::visualLiveOff);
			if (app.sound.usable()) drawSoundButton(c, app.sound, lay::liveSound, true);
			std::vector<const Slot*> later;
			for (auto& s : app.live.slots) if (s.start > clock && s.start < clock + 24 * 3600 && later.size() < (app.waiting() || !app.isLive ? 2 : 3)) later.push_back(&s);
			if (later.empty()) return;
			c.text("Coming up, New York time", 24, 306, Font::Small, Accent);
			int y = 336;
			for (auto* s : later)
			{
				int w = c.text(s->when, 24, y, Font::Small, Dim, Align::Left, 180);
				c.text(s->name, std::max(200, 24 + w + 12), y, Font::Small, Text, Align::Left, 616 - std::max(200, 24 + w + 12));
				y += 28;
			}
		}

		void mineHints(Canvas& c, const App& app, bool any, const char* a, const char* held)
		{
			int at = app.mine < 2 ? app.mineSets[app.mine].cursor : app.mineNames[app.mine - 2].cursor;
			if (!any) hints(c, {{"Left Right", "Kind"}, {"L R", "Tabs"}, {"X", "Search"}, {"B", "Close"}});
			else if (app.gone(at)) hints(c, {{"A", "Put back"}, {"Left Right", "Kind"}, {"L R", "Tabs"}, {"X", "Search"}, {"B", "Close"}});
			else hints(c, {{"A", a}, {"Hold A", held}, {"Left Right", "Kind"}, {"L R", "Tabs"}, {"X", "Search"}});
		}

		void playerView(Canvas& c, const App& app)
		{
			const Set& s = app.current;
			c.pixels(art::back, 22, 23, Accent);
			c.text("Back", 40, 23, Font::Body, Text);
			bool star = app.library.has(s.id);
			c.roundRect(lay::setStar, Panel, 12);
			c.pixels(star ? art::starOn : art::starOff, lay::setStar.x + lay::setStar.w / 2, lay::setStar.y + lay::setStar.h / 2, star ? Accent : Text);
			std::string st = app.stateText();
			visualKeys(c, app, lay::visualSet);
			bool note = st.empty() && app.continued();
			if (note) st = "Continued at " + clockText(app.startedAt());
			if (st.empty() && (app.sound.there() || app.sound.onBlue())) st = "On " + app.sound.name();
			bool twoKeys = app.showVisuals() && app.active();		// they take the corner
			const Color stCol = app.state == State::Failed ? Red : note ? Accent : Dim;
			if (!twoKeys) c.text(st, 624, 23, Font::Small, stCol, Align::Right, 380);
			c.text(s.title, 320, 66, Font::Title, Text, Align::Center, 600);		// an accent stays clear of the keys above
			if (twoKeys && !st.empty()) c.text(st, 320, 99, Font::Small, stCol, Align::Center, 600);
			else c.text(join(join(s.when, s.location, " · "), s.genres, " · "), 320, 99, Font::Small, Dim, Align::Center, 600);

			double pos = app.position(), len = app.length();
			int w = len > 0 ? (int)(lay::bar.w * std::min(1.0, pos / len)) : 0;
			c.fill(lay::bar, Line);
			c.fill({lay::bar.x, lay::bar.y, w, lay::bar.h}, Accent);
			if (len > 0) for (auto& t : s.tracks) if (t.at > 0 && t.at < len) c.fill({lay::bar.x + (int)(lay::bar.w * t.at / len), lay::bar.y, 1, lay::bar.h}, Back);
			c.roundRect({lay::bar.x + w - 9, lay::bar.y - 5, 18, 18}, Text, 9);
			c.text(clockText(pos), lay::bar.x, 162, Font::Small, app.seeking() ? Accent : Dim);
			c.text(clockText(len), lay::bar.x + lay::bar.w, 162, Font::Small, Dim, Align::Right);

			for (const Rect* r : {&lay::rew, &lay::fwd})
			{
				c.roundRect(*r, Panel, 12);
				c.text(r == &lay::rew ? "-30 s" : "+30 s", r->x + r->w / 2, r->y + r->h / 2, Font::Body, Text, Align::Center);
			}
			if (app.sound.usable()) drawSoundButton(c, app.sound, lay::setSound, false);
			c.roundRect(lay::play, Accent, 14);
			transport(c, app, lay::play.x + lay::play.w / 2, lay::play.y + lay::play.h / 2, Ink);

			if (s.tracks.empty()) { c.text("No track list for this set", 320, 330, Font::Small, Dim, Align::Center); return; }
			c.clip(&lay::tracks);
			int now = app.trackAt(pos);
			for (int i = std::max(0, (int)(app.trackScroll / lay::TrackH)); i < (int)s.tracks.size(); i++)
			{
				int y = lay::tracks.y + (int)(i * lay::TrackH - app.trackScroll), cy = y + lay::TrackH / 2;
				if (y >= lay::tracks.y + lay::tracks.h) break;
				if (i == now) c.roundRect({6, y + 1, 628, lay::TrackH - 2}, Panel, 8);
				c.text(clockText(s.tracks[i].at), 84, cy, Font::Small, i == now ? Accent : Dim, Align::Right);
				c.text(trackName(s.tracks[i]), 100, cy, Font::Small, i == now ? Accent : Text, Align::Left, 524);
			}
			c.clip(nullptr);
		}
	}

	void setAccent(uint32_t color, uint32_t ink) { Accent = rgb(color); Ink = rgb(ink); }
	Color accentColor() { return Accent; }
	Color inkColor() { return Ink; }
	void drawHints(Canvas& c, const std::vector<std::pair<const char*, const char*>>& list) { hints(c, list); }

	// What was typed, and the keys
	void drawTyping(Canvas& c, const std::string& query, const char* empty, const KeyPad& pad)
	{
		c.roundRect(lay::field, Panel, 10);
		int cy = lay::field.y + lay::field.h / 2, x = lay::field.x + 14;
		if (query.empty()) c.text(empty, x + 8, cy, Font::Body, Dim);
		else
		{
			// The end stays in view when it is long
			std::string s = query;
			while (c.width(s, Font::Body) > lay::field.w - 100) s.erase(0, 1);
			x += c.width(s, Font::Body);
			c.text(s, lay::field.x + 14, cy, Font::Body, Text);
			c.pixels(art::erase, lay::wipe.x + lay::wipe.w / 2, cy, Dim);
		}
		c.fill({x + 2, cy - 13, 3, 26}, Accent);
		for (int row = 0; row < lay::KeyRows; row++)
			for (int col = 0; col < lay::KeyCols;)
			{
				int k = KeyPad::at(row, col), n = 1;
				while (col + n < lay::KeyCols && KeyPad::at(row, col + n) == k) n++;
				bool on = row == pad.row && pad.col >= col && pad.col < col + n;
				int a = col + (k == 'a'), b = col + n - (k == 'l');		// these two are drawn like the other letters
				int x0 = lay::keys.x + a * lay::keys.w / lay::KeyCols, x1 = lay::keys.x + b * lay::keys.w / lay::KeyCols;
				Rect r{x0 + 3, lay::keys.y + row * lay::KeyH + 3, x1 - x0 - 6, lay::KeyH - 6};
				c.roundRect(r, on ? Accent : Panel, 8);
				std::string name = k == KeyPad::Space ? "Space" : k == KeyPad::Delete ? "Delete" : k == KeyPad::Go ? "Show results" : std::string(1, (char)k);
				c.text(name, r.x + r.w / 2, r.y + r.h / 2, k == KeyPad::Go || k == KeyPad::Delete ? Font::Small : Font::Body, on ? Ink : k == KeyPad::Go ? Accent : Text, Align::Center);
				col += n;
			}
	}

	void drawTop(Canvas& c, const App& app, const Player& player, bool fresh, const SysInfo& sys, int plate, const Loading& loading)
	{
		int64_t clock = time(nullptr);
		c.begin(rgb(0));
		bool visual = c.hasLive();
		const Picture* p = visual ? nullptr : player.picture();
		std::string st = app.stateText(), title = app.nowTitle(clock);
		bool cover = visual ? app.visualFull : app.fill && p, on = p || visual;
		if (visual && !app.visuals && st.empty()) st = "Loading the video...";
		bool sign = !visual && loading.on();
		if (sign && app.state == State::Connecting && !app.seeking() && app.sound.notice().empty()) st.clear();	// it says the same
		if (visual) c.live(cover ? Rect{0, 0, 640, 480} : Rect{0, 60, 640, 360});
		else if (p)
		{
			int h = std::min(480, (int)(640 / p->aspect + 0.5));
			if (cover) c.video(*p, fresh, {0, 0, 640, 480}, true);
			else c.video(*p, fresh, {0, (480 - h) / 2, 640, h});
		}
		else
		{
			int up = sign ? 110 : 0;
			c.text("The Lot Radio", 320, 190 - up, Font::Title, Text, Align::Center);
			c.text(title, 320, 236 - up, Font::Body, Dim, Align::Center, 600);
			c.text(st, 320, sign ? 400 : 276, Font::Small, app.state == State::Failed ? Red : Accent, Align::Center, 600);
		}
		if (sign)
		{
			if (p) loading.dark(c);
			loading.draw(c, 320, p ? 240 : 260, 110);
		}
		if (on && !cover)
		{
			c.text(title, 14, 30, Font::Body, Text, Align::Left, 500);
			std::string right = twoDigits(sys.hour) + ":" + twoDigits(sys.minute);
			if (sys.battery >= 0) right += "  " + std::to_string(sys.battery) + "%" + (sys.charging ? "+" : "");
			c.text(right, 626, 30, Font::Small, Dim, Align::Right);
			if (app.isLive)
			{
				const Slot* s = app.onAir(clock);
				c.pixels(art::dot, 22, 450, Red);
				c.text(join("Live", s ? s->when : "", " · "), 38, 450, Font::Small, Dim, Align::Left, 588);
			}
			else
			{
				int t = app.trackAt(app.position());
				int w = c.text(clockText(app.position()) + " / " + clockText(app.length()), 626, 450, Font::Small, Dim, Align::Right);
				if (t >= 0) c.text(trackName(app.current.tracks[t]), 14, 450, Font::Small, Text, Align::Left, 588 - w);
			}
		}
		if (visual && plate) drawVisualName(c, app, plate > 1, cover);
		if (on && !st.empty())
		{
			int w = std::min(600, c.width(st, Font::Body)) + 40;
			int y = sign ? 372 : 240;
			c.roundRect({320 - w / 2, y - 24, w, 48}, rgb(0x0B0B0B, 215), 12);
			c.text(st, 320, y, Font::Body, Text, Align::Center, 600);
		}
	}

	void drawBottom(Canvas& c, const App& app)
	{
		int64_t clock = time(nullptr);
		c.begin(Back);
		if (app.askQuit)
		{
			c.text("Close The Lot Radio?", 320, 180, Font::Title, Text, Align::Center);
			c.roundRect(lay::yes, Accent, 14);
			c.text("Close", lay::yes.x + lay::yes.w / 2, lay::yes.y + 30, Font::Body, Ink, Align::Center);
			c.roundRect(lay::no, Panel, 14);
			c.text("Stay", lay::no.x + lay::no.w / 2, lay::no.y + 30, Font::Body, Text, Align::Center);
			hints(c, {{"A", "Close"}, {"B", "Stay"}});
			return;
		}
		if (app.sound.page() != Sound::Page::Shut) { drawSoundPage(c, app.sound); return; }
		if (app.vis.shown()) { drawVisualPage(c, app); return; }
		if (app.menu) { menuView(c, app); return; }
		if (app.inPlayer)
		{
			playerView(c, app);
			bool list = !app.current.tracks.empty();
			std::vector<std::pair<const char*, const char*>> h{{"A", app.state == State::Playing ? "Pause" : "Play"}, {"Hold A", "More"}, {"Left Right", "30 s"}, {"L R", list ? "Track" : "5 min"}, {"B", "Back"}};
			if (app.hasSoundKey()) h.insert(h.begin() + 4, {"X", "Sound"});
			else h.insert(h.begin() + 4, {"Y", app.fillShort()});
			hints(c, h);
			return;
		}
		tabs(c, app);
		if (app.tab == Tab::Live)
		{
			liveView(c, app, clock);
			const Heard* next = app.waiting();
			if (!app.isLive) mini(c, app, clock);
			else if (next) waitingBar(c, *next);
			std::vector<std::pair<const char*, const char*>> h{{"A", app.isLive && app.active() ? "Stop" : "Play"}, {"L R", "Tabs"}, {"Y", next ? app.fillShort() : app.fillText()}, {"B", "Close"}};
			if (app.hasSoundKey()) h.insert(h.begin() + 2, {"X", "Sound"});
			if (next) h.insert(h.begin() + 1, {"Select", "Continue"});
			hints(c, h);
			return;
		}
		if (app.tab == Tab::Search && app.typing)
		{
			keyboard(c, app);
			hints(c, {{"A", "Type"}, {"B", app.query.empty() ? "Back" : "Delete"}, {"Y", "Space"}, {"X", "Results"}, {"L R", "Tabs"}});
			return;
		}
		mini(c, app, clock);
		if (app.slotOpen)
		{
			slotView(c, app);
			if (app.slot.start <= clock && clock < app.slot.end) hints(c, {{"A", "Watch live"}, {"B", "Back"}});
			else hints(c, {{"B", "Back"}});
		}
		else if (app.tab == Tab::Calendar)
		{
			calendarView(c, app, clock);
			hints(c, {{"A", "Details"}, {"Left Right", "Day"}, {"L R", "Tabs"}, {"X", "Search"}, {"B", "Close"}});
		}
		else if (app.inNames())
		{
			namesView(c, app);
			bool any = !app.nameList().names.empty();
			if (app.tab == Tab::Mine) mineHints(c, app, any, "Sets", "Favorite");
			else if (app.tab == Tab::Search) hints(c, {{"A", "Sets"}, {"Hold A", "Favorite"}, {"Left Right", "Kind"}, {"X", "Keyboard"}, {"B", "Back"}});
			else if (app.tab == Tab::Shows) hints(c, {{"A", "Sets"}, {"Hold A", "Favorite"}, {"Y", app.showPicks ? "All" : "Picks"}, {"Left Right", "Letter"}, {"X", "Search"}});
			else hints(c, {{"A", "Sets"}, {"Hold A", "Favorite"}, {"Left Right", "Letter"}, {"L R", "Tabs"}, {"X", "Search"}});
		}
		else if (const SetList* l = app.setList())
		{
			setsView(c, app, *l);
			if (l->kind == Kind::Mine) mineHints(c, app, !l->sets.empty(), "Play", "More");
			else if (l->kind == Kind::Search) hints(c, {{"A", "Play"}, {"Hold A", "More"}, {"Left Right", "Kind"}, {"X", "Keyboard"}, {"B", "Back"}});
			else hints(c, {{"A", "Play"}, {"Hold A", "More"}, {"Y", l->newest ? "Oldest" : "Newest"}, {"Hold Y", l->picks ? "All" : "Picks"}, {"L R", "Tabs"}, {"X", "Search"}});
		}
	}
}
