#include "app.h"
#include "core/text.h"
#include <algorithm>
#include <cmath>
#include <ctime>
#include <unordered_map>

namespace ba
{
	namespace
	{
		const char* const LiveUrl = "https://live-test.thelotradio.com/live/index.m3u8";	// until the site has answered
		constexpr int64_t FirstPicture = 20000, Stall = 12000, LongPause = 20000, HoldMs = 500;
		constexpr int MaxRetries = 3;
	}

	void App::start(int64_t now)
	{
		sound.onMove = [this] { opened = lastTick; };		// time for it to begin before the stream counts as stuck
		sound.start();
		askLive(now);
		loadMore(all, false);
		loadNames(1);		// they come with the app; new sets are counted in the background
		playLive(now);
	}

	// ---- the archive

	void App::loadMore(SetList& l, bool again)
	{
		if (again) { l.sets.clear(); l.next.clear(); l.total = 0; l.cursor = 0; l.scroll = 0; l.loading = l.asked = false; }
		if (l.loading || (l.asked && l.next.empty() && l.err == Err::None)) return;
		l.loading = l.asked = true;
		l.err = Err::None;
		l.tag = ++lastTag;
		site.askSets(l.tag, l.next, l.newest, l.kind, l.key, l.picks);
		changed();
	}

	bool App::answerSets(SiteAnswer& a)
	{
		for (SetList* l : {&all, &chosen[0], &chosen[1], &chosen[2], &chosen[3], &found})
		{
			if (a.tag != l->tag) continue;		// no list has the tag when the order or the choice was changed meanwhile
			l->loading = false;
			l->err = a.err;
			if (a.err != Err::None) return true;
			l->total = a.page.total;
			l->next = a.page.next;
			for (auto& s : a.page.sets)
				if (std::none_of(l->sets.begin(), l->sets.end(), [&](const Set& o) { return o.id == s.id; })) l->sets.push_back(std::move(s));
			return true;
		}
		return false;
	}

	// ---- shows and artists

	void App::loadNames(int w)
	{
		if (!w && showPicks && !pickNames.loading && !pickNames.done)
		{
			pickNames.loading = true;
			pickNames.err = Err::None;
			pickNames.tag = ++lastTag;
			site.askPicked(pickNames.tag);
			changed();
		}
		if (!index) for (auto& l : names) { l.loading = true; l.err = Err::None; }
		site.askIndex();
		changed();
	}

	bool App::answerNames(SiteAnswer& a)
	{
		for (NameList* h : {&hits[0], &hits[1]})
			if (a.type == SiteAnswer::Names && a.tag == h->tag)
			{
				h->loading = false;
				h->err = a.err;
				h->names = std::move(a.names.names);	// the best match first
				h->total = a.names.total;
				return true;
			}
		if (a.type == SiteAnswer::Picked && a.tag == pickNames.tag)
		{
			pickNames.loading = false;
			pickNames.err = a.err;
			pickNames.done = a.err == Err::None;
			mergeNames(pickNames.names, a.names.names);
			fitPicks();
			return true;
		}
		if (a.type != SiteAnswer::AllNames) return false;
		if (a.index) index = a.index;
		for (int w = 0; w < 2; w++)
		{
			NameList& l = names[w];
			l.loading = false;
			l.err = index ? Err::None : a.err;
			if (!a.index) continue;
			std::string at = l.cursor > 0 && l.cursor < (int)l.names.size() ? l.names[l.cursor].key : "";
			int before = l.cursor;
			l.names = index->names[w];
			l.total = (int)l.names.size();
			l.done = true;
			library.refresh(w ? Kind::Artist : Kind::Show, l.names);
			if (at.empty()) continue;
			for (size_t i = 0; i < l.names.size(); i++) if (l.names[i].key == at) { l.cursor = (int)i; break; }
			l.scroll = std::max(0.0, l.scroll + (l.cursor - before) * lay::RowH);	// the same names stay in view
		}
		fitPicks();
		return true;
	}

	// The shows with staff picks get their notes and numbers of sets from the list of all shows
	void App::fitPicks()
	{
		if (pickNames.names.empty()) return;
		std::unordered_map<std::string, const Name*> all;
		for (auto& n : names[0].names) all[lower(n.name)] = &n;
		for (auto& p : pickNames.names)
			if (auto i = all.find(lower(p.name)); i != all.end())
			{
				int picks = p.picks;
				p = *i->second;
				p.picks = picks;
			}
	}

	bool App::canPick() const
	{
		if (inPlayer || askQuit || menu || slotOpen || vis.shown() || sound.page() != Sound::Page::Shut) return false;
		const SetList* l = setList();
		return l ? l->fromSite() : tab == Tab::Shows;
	}

	void App::togglePicks()
	{
		if (!canPick()) return;
		fling = 0;
		if (SetList* l = setList()) { l->picks = !l->picks; loadMore(*l, true); }
		else
		{
			showPicks = !showPicks;
			loadNames(0);
			clampScroll();
		}
		changed();
	}

	void App::choose(int w, const Name& name)
	{
		SetList& l = chosen[w];
		picked[w] = true;
		Kind kind = kindOfNames();
		const Name* same = index ? index->exact(kind, name) : nullptr;		// spelled as the filter wants it
		const Name n = same ? *same : name;
		bool picks = tab == Tab::Shows && showPicks;		// the page begins as the list it was opened from
		if (l.key != n.key || l.kind != kind || l.picks != picks || l.err != Err::None)
		{
			l = SetList();
			l.kind = kind;
			l.key = n.key;
			l.title = n.name;
			l.from = n;
			l.picks = picks;
			loadMore(l, true);
		}
		fling = 0;
		changed();
	}

	void App::toLetter(int l)
	{
		NameList& n = nameList();
		size_t i = 0;
		while (i < n.names.size() && letterOf(n.names[i].name) < l) i++;
		if (n.names.empty()) return;
		n.cursor = (int)std::min(i, n.names.size() - 1);
		n.scroll = n.cursor * lay::RowH;
		clampScroll();
		changed();
	}

	// ---- search

	// The US layout of phones, two columns a key: A to L stand half a key in, and Delete is at the end of the last row of letters.
	// A and L also take the touches beside them. '<' is Delete, '>' shows the results
	void App::edited(int64_t now)
	{
		searchAt = now + 600;
		changed();
	}

	void App::pressKey(int k, int64_t now)
	{
		if (k == KeyPad::Go) { showResults(now); return; }
		if (k == KeyPad::Delete) { if (query.empty()) return; query.pop_back(); }		// only the keys above can be in it, a byte each
		else if (query.size() >= 40 || (k == KeyPad::Space && (query.empty() || query.back() == ' '))) return;
		else query += (char)k;
		edited(now);
	}

	// Asks for all three at once, so that the numbers of each can be shown while typing
	void App::runSearch(bool onlyClear)
	{
		searchAt = 0;
		std::string words = onlyClear ? "" : trim(query);
		if (words == searched && found.err == Err::None && hits[0].err == Err::None && hits[1].err == Err::None) return;
		searched = words;
		found = SetList();
		hits[0] = hits[1] = NameList();
		picked[2] = false;
		changed();
		if (words.empty()) return;
		for (int i : {0, 1})
		{
			hits[i].loading = true;
			hits[i].tag = ++lastTag;
			site.askSearch(hits[i].tag, i ? Kind::Artist : Kind::Show, words);
		}
		found.kind = Kind::Search;
		found.key = words;
		loadMore(found, true);
	}

	void App::showResults(int64_t now)
	{
		(void)now;
		if (trim(query).empty()) return;
		runSearch();
		typing = false;
		fling = 0;
		changed();
	}

	void App::setScope(int to)
	{
		scope = std::max(0, std::min(2, to));
		picked[2] = false;
		fling = 0;
		changed();
	}

	void App::searchButton(Btn b, int64_t now, bool repeat)
	{
		if (pad.move(b)) { changed(); return; }
		switch (b)
		{
		case Btn::A: if (!repeat) pressKey(pad.key(), now); break;
		case Btn::Y: if (!repeat) pressKey(KeyPad::Space, now); break;
		case Btn::X: if (!repeat) showResults(now); break;
		case Btn::B:
			if (!query.empty()) pressKey(KeyPad::Delete, now);
			else if (!repeat) setTab(before);
			break;
		default: break;
		}
		changed();
	}

	// ---- the calendar

	std::string App::today(int64_t clock) const
	{
		int offset = -5 * 3600;
		for (auto& s : live.slots) if (s.start <= clock) offset = s.offset;		// winter or summer time
		time_t t = clock + offset;
		struct tm d;
		gmtime_r(&t, &d);
		char b[24];
		strftime(b, sizeof b, "%Y-%m-%d", &d);
		return b;
	}

	std::vector<const Slot*> App::daySlots() const
	{
		std::vector<const Slot*> r;
		for (auto& s : live.slots) if (s.day == day) r.push_back(&s);
		return r;
	}

	void App::showDay(const std::string& d, int64_t clock)
	{
		day = d;
		calendar = Rows();
		fling = 0;
		auto list = daySlots();
		for (size_t i = 0; i < list.size(); i++) if (list[i]->start <= clock) calendar.cursor = clock < list[i]->end ? (int)i : 0;
		calendar.scroll = std::max(0, calendar.cursor - 1) * lay::RowH;
		clampScroll();
		changed();
	}

	void App::moveDay(int d)
	{
		std::string to;
		for (auto& s : live.slots)		// in order of time
		{
			if (d < 0 && s.day < day) to = s.day;
			if (d > 0 && s.day > day) { to = s.day; break; }
		}
		if (!to.empty()) showDay(to, time(nullptr));
	}

	// ---- what is kept on the card

	const SetList* App::setList() const
	{
		switch (tab)
		{
		case Tab::Sets: return &all;
		case Tab::Shows: case Tab::Artists: return picked[which()] ? &chosen[which()] : nullptr;
		case Tab::Search: return typing ? nullptr : picked[2] ? &chosen[2] : scope ? nullptr : &found;
		case Tab::Mine: return picked[3] ? &chosen[3] : mine < 2 ? &mineSets[mine] : nullptr;
		default: return nullptr;
		}
	}

	bool App::gone(int i) const
	{
		if (tab != Tab::Mine || picked[3] || i < 0) return false;
		size_t n = i;
		if (mine == 0) return n < library.recent.size() && library.recent[n].gone;
		if (mine == 1) return n < library.sets.size() && library.sets[n].gone;
		auto& l = mine == 2 ? library.shows : library.artists;
		return n < l.size() && l[n].gone;
	}

	// The lists of Mine follow the library; the cursor stays on what it was on
	void App::refreshMine()
	{
		if (mineSeen == library.revision) return;
		mineSeen = library.revision;
		for (int m = 0; m < 2; m++)
		{
			SetList& l = mineSets[m];
			std::string at = l.cursor < (int)l.sets.size() ? l.sets[l.cursor].id : "";
			l.kind = Kind::Mine;
			l.asked = true;
			l.sets.clear();
			if (m) for (auto& f : library.sets) l.sets.push_back(f.item);
			else for (auto& h : library.recent) l.sets.push_back(h.set);
			l.total = (int)(m ? std::count_if(library.sets.begin(), library.sets.end(), [](auto& f) { return !f.gone; }) : std::count_if(library.recent.begin(), library.recent.end(), [](auto& h) { return !h.gone; }));
			for (size_t i = 0; i < l.sets.size(); i++) if (l.sets[i].id == at) l.cursor = (int)i;
			l.cursor = std::max(0, std::min(l.cursor, (int)l.sets.size() - 1));
		}
		for (int m = 0; m < 2; m++)
		{
			NameList& l = mineNames[m];
			std::string at = l.cursor < (int)l.names.size() ? l.names[l.cursor].key : "";
			l.names.clear();
			l.total = 0;
			for (auto& f : m ? library.artists : library.shows) { l.names.push_back(f.item); l.total += !f.gone; }
			for (size_t i = 0; i < l.names.size(); i++) if (l.names[i].key == at) l.cursor = (int)i;
			l.cursor = std::max(0, std::min(l.cursor, (int)l.names.size() - 1));
		}
		if (tab == Tab::Mine) clampScroll();
		changed();
	}

	void App::setMine(int m)
	{
		mine = std::max(0, std::min(3, m));
		picked[3] = false;
		fling = 0;
		library.tidy();
		refreshMine();
		clampScroll();
		changed();
	}

	void App::listen(int64_t now, bool save)
	{
		if (isLive || !logging || seeking() || (state != State::Playing && state != State::Paused)) return;
		if (!goodSince || now - goodSince < 2000) return;		// the clock is not sure right after a start
		const Heard* h = library.find(current.id);
		if ((!h || h->done) && heardFor < Library::Started) return;
		bool wasDone = h && h->done;
		library.heard(current, position(), length(), time(nullptr));
		if (save || now - savedAt >= 15000 || wasDone) { savedAt = now; library.savePlace(); }
	}

	void App::finish() { listen(lastTick, true); }

	void App::goOn(int64_t now) { if (const Heard* h = library.unfinished()) playSet(h->set, now); }

	double App::menuPlace() const
	{
		if (!isLive && current.id == menuSet.id && active()) return position();
		const Heard* h = library.find(menuSet.id);
		return h && !h->done ? h->pos : 0;
	}

	std::vector<App::Act> App::menuActs() const
	{
		std::vector<Act> r{Act::StarSet};
		if (!menuSet.showKey.empty()) r.push_back(Act::StarShow);
		if (!menuSet.showKey.empty()) r.push_back(Act::OpenShow);
		if (!menuSet.artistKeys.empty()) r.push_back(Act::OpenArtist);
		if (menuPlace() >= 1 && !menuSet.url.empty()) r.push_back(Act::FromStart);
		if (!inPlayer && tab == Tab::Mine && !mine && !picked[3]) { r.push_back(Act::Remove); r.push_back(Act::Clear); }
		return r;
	}

	void App::openMenu(const Set& s)
	{
		menuSet = s;
		menuCursor = 0;
		menu = true;
		askClear = false;
		fling = 0;
		changed();
	}

	void App::discard(const std::string& id) { library.remove(id); if (current.id == id) logging = false; }

	void App::act(Act a, int64_t now)
	{
		bool on = !isLive && active() && current.id == menuSet.id;
		if (a == Act::Clear) { askClear = true; changed(); return; }
		menu = a == Act::StarSet || a == Act::StarShow;		// stays, to show which star it was
		if (a == Act::StarSet) library.toggle(menuSet);
		else if (a == Act::StarShow) library.toggle(Kind::Show, {menuSet.show, menuSet.showKey, "", 0});
		else if (a == Act::OpenShow || a == Act::OpenArtist)
		{
			bool who = a == Act::OpenArtist;
			const std::string& key = who ? menuSet.artistKeys[0] : menuSet.showKey;
			Name n{shown(key), key, "", 0};
			inPlayer = slotOpen = false;
			setTab(who ? Tab::Artists : Tab::Shows);
			if (!who) showPicks = false;
			choose(which(), n);
		}
		else if (a == Act::Remove) discard(menuSet.id);
		else if (on) { seekTo(0, now, 0); openPlayer(); }
		else playSet(menuSet, now, true);
		refreshMine();
		changed();
	}

	void App::menuButton(Btn b, int64_t now)
	{
		if (askClear)
		{
			if (b == Btn::X) { library.clear(); logging = false; menu = askClear = false; refreshMine(); }
			else if (b == Btn::A || b == Btn::B) menu = askClear = false;
			return;
		}
		auto acts = menuActs();
		int n = (int)acts.size();
		menuCursor = std::min(menuCursor, n - 1);
		if (b == Btn::Up) menuCursor = std::max(0, menuCursor - 1);
		else if (b == Btn::Down) menuCursor = std::min(n - 1, menuCursor + 1);
		else if (b == Btn::A) act(acts[menuCursor], now);
		else if (b == Btn::B) menu = false;
	}

	void App::menuTouch(int x, int y, int64_t now)
	{
		if (askClear)
		{
			if (lay::yes.has(x, y)) menuButton(Btn::X, now);
			else if (lay::no.has(x, y)) menuButton(Btn::B, now);
			return;
		}
		auto acts = menuActs();
		int i = (y - lay::list.y) / menuRow();
		if (y < 48 && x < 320) menu = false;
		else if (lay::list.has(x, y) && i < (int)acts.size()) { menuCursor = i; act(acts[i], now); }
	}

	void App::starPage()
	{
		const SetList* l = setList();
		if (l && (l->kind == Kind::Show || l->kind == Kind::Artist)) library.toggle(l->kind, l->from);
		changed();
	}

	bool App::canHold() const
	{
		if (askQuit || menu || slotOpen || vis.shown() || sound.page() != Sound::Page::Shut) return false;
		if (inPlayer) return true;
		return tab != Tab::Live && tab != Tab::Calendar && rowCount() > 0;
	}

	void App::hold(int64_t now)
	{
		if (!canHold()) return;
		if (inPlayer) { openMenu(current); return; }
		if (inNames())
		{
			const NameList& l = nameList();
			if (l.cursor < (int)l.names.size()) library.toggle(kindOfNames(), Name(l.names[l.cursor]));
			refreshMine();
			changed();
			return;
		}
		SetList* l = setList();
		if (!l || l->cursor >= (int)l->sets.size()) return;
		if (gone(l->cursor)) activate(now);
		else openMenu(l->sets[l->cursor]);
	}

	// ---- all lists

	Rows* App::rows()
	{
		if (tab == Tab::Calendar) return &calendar;
		if (inNames()) return &nameList();
		return setList();
	}

	int App::rowCount() const
	{
		if (tab == Tab::Calendar) return (int)daySlots().size();
		if (inNames()) return (int)nameList().names.size();
		const SetList* l = setList();
		return l ? (int)l->sets.size() : 0;
	}

	void App::activate(int64_t now)
	{
		Rows* r = rows();
		int n = rowCount();
		if (r && r->cursor < n && gone(r->cursor))		// put it back
		{
			if (!mine) { library.putBack(mineSets[0].sets[r->cursor].id); if (mineSets[0].sets[r->cursor].id == current.id) logging = true; }
			else if (mine == 1) library.toggle(Set(mineSets[1].sets[r->cursor]));
			else library.toggle(kindOfNames(), Name(nameList().names[r->cursor]));
			refreshMine();
		}
		else if (inNames())
		{
			NameList& l = nameList();
			if (l.cursor < n) choose(which(), l.names[l.cursor]);
			else if (l.err != Err::None) { if (tab == Tab::Search) runSearch(); else loadNames(which()); }
		}
		else if (tab == Tab::Calendar)
		{
			if (r->cursor < n) { slot = *daySlots()[r->cursor]; slotOpen = true; }
			else if (!liveKnown) askLive(now);
		}
		else if (SetList* l = setList())
		{
			if (l->cursor < n) playSet(l->sets[l->cursor], now);
			else if (l->err != Err::None) loadMore(*l, false);
		}
		changed();
	}

	void App::askLive(int64_t now) { liveAsked = now; site.askLive(); }

	void App::moveCursor(int d)
	{
		Rows* r = rows();
		int n = rowCount();
		if (!r) return;
		if (!n) { SetList* l = setList(); if (l && l->err != Err::None) loadMore(*l, false); return; }
		r->cursor = std::max(0, std::min(n - 1, r->cursor + d));
		fling = 0;
		double top = r->cursor * lay::RowH;
		r->scroll = std::min(top, std::max(r->scroll, top + lay::RowH - lay::list.h));
		clampScroll();
		if (SetList* l = setList()) if (l->cursor + 8 >= n && l->err == Err::None) loadMore(*l, false);
		changed();
	}

	void App::clampScroll()
	{
		double most;
		if (Rows* r = rows())
		{
			const SetList* l = setList();
			bool more = l ? !l->next.empty() || l->err != Err::None : inNames() && nameList().err != Err::None;		// a row for "Loading" or the error
			most = (double)(rowCount() + more) * lay::RowH - lay::list.h;
			r->scroll = std::max(0.0, std::min(r->scroll, most));
		}
		most = (double)current.tracks.size() * lay::TrackH - lay::tracks.h;
		trackScroll = std::max(0.0, std::min(trackScroll, most));
	}

	void App::setTab(Tab t)
	{
		if (tab == t) return;
		if (t == Tab::Search) { before = tab; if (query.empty()) typing = true; }
		tab = t;
		fling = 0;
		library.tidy();
		refreshMine();
		if (t == Tab::Mine) { mine = 0; picked[3] = false; clampScroll(); }		// the log is always one press away
		if (inNames() && t != Tab::Search && t != Tab::Mine) loadNames(which());
		if (t == Tab::Calendar) showDay(today(time(nullptr)), time(nullptr));
		changed();
	}

	// ---- playing

	void App::connect(double at, int64_t now, bool keepPicture)
	{
		resumeAt = at;
		opened = now;
		goodSince = 0;
		retryAt = 0;
		pausedAt = 0;
		playErr = Err::None;
		state = State::Connecting;
		player.open(++req, isLive ? (live.url.empty() ? LiveUrl : live.url) : current.url, isLive, at, keepPicture);
		changed();
	}

	void App::playLive(int64_t now)
	{
		listen(now, true);
		isLive = true;
		retries = 0;
		target = -1;
		sound.again();
		connect(0, now, false);
	}

	void App::playSet(Set s, int64_t now, bool fromStart)		// a copy: s may be in a list that changes here
	{
		if (s.url.empty()) return;
		if (!isLive && active() && current.id == s.id) { openPlayer(); return; }	// already on: just go to it
		listen(now, true);
		double at = fromStart ? 0 : library.resumeAt(s.id);
		const Heard* h = library.find(s.id);
		isLive = false;
		logging = true;
		heardFor = 0;
		noteAt = at > 0 && h ? h->pos : 0;
		noteUntil = noteAt > 0 ? now + 60000 : 0;		// until it plays, and then a few seconds
		current = s;
		retries = 0;
		target = -1;
		trackScroll = 0;
		shownTrack = -2;
		sound.again();
		connect(at, now, false);
		openPlayer();
	}

	void App::openPlayer() { library.tidy(); refreshMine(); inPlayer = true; shownTrack = -2; trackTouched = -100000; changed(); }

	void App::stop()
	{
		player.close();
		state = State::Stopped;
		target = -1;
		changed();
	}

	void App::toggle(int64_t now)
	{
		if (isLive) { if (active()) stop(); else playLive(now); return; }
		switch (state)
		{
		case State::Playing:
			listen(now, true);
			player.pause(true);
			state = State::Paused;
			pausedAt = now;
			break;
		case State::Paused:
			// After a long pause the server has dropped the connection, so go on with a new one
			if (now - pausedAt > LongPause) { retries = 0; connect(position(), now, true); }
			else { player.pause(false); state = State::Playing; opened = now; }
			break;
		case State::Connecting: case State::Waiting: resumeAt = position(); target = -1; stop(); break;
		case State::Ended: retries = 0; sound.again(); connect(0, now, false); break;
		case State::Stopped: case State::Failed: retries = 0; sound.again(); connect(resumeAt, now, false); break;
		}
		changed();
	}

	void App::fail(Err e, int64_t now)
	{
		double at = position(), len = length();
		if (!isLive && e == Err::Ended && len > 0 && at > len - 10)
		{
			player.close();
			state = State::Ended;
			if (logging) library.finished(current.id);
			resumeAt = 0;
			target = -1;
			// The last picture would stand still: the radio goes on with Live
			logging = false;
			if (inPlayer) { inPlayer = menu = false; setTab(Tab::Live); }	// who looks through a list stays there
			playLive(lastTick);
			return;
		}
		player.close();
		if (!isLive) resumeAt = at;
		playErr = e;
		target = -1;
		bool again = isTransient(e) && retries < MaxRetries;
		state = again ? State::Waiting : State::Failed;
		if (again) retryAt = now + 1500 * (int64_t)(1 << retries++);
		changed();
	}

	double App::length() const
	{
		double d = isLive ? 0 : player.duration();
		return d > 0 ? d : isLive ? 0 : current.length;
	}

	double App::position() const
	{
		if (isLive) return 0;
		if (target >= 0) return target;
		if (state == State::Playing || state == State::Paused) return player.position();
		return state == State::Ended ? length() : resumeAt;
	}

	// Presses add up; the jump is made when they stop
	void App::seekTo(double t, int64_t now, int delay)
	{
		if (isLive || length() <= 0) return;
		target = std::max(0.0, std::min(t, length() - 3));
		seekAt = now + delay;
		changed();
	}

	void App::seekBy(double d, int64_t now) { seekTo(position() + d, now, 450); }

	int App::trackAt(double pos) const
	{
		int r = -1;
		for (size_t i = 0; i < current.tracks.size() && current.tracks[i].at <= pos + 0.5; i++) r = (int)i;
		return r;
	}

	void App::skipTrack(int dir, int64_t now)
	{
		if (isLive) return;
		if (current.tracks.empty()) { seekBy(dir * 300, now); return; }
		double pos = position();
		int i = trackAt(pos);
		if (dir > 0)
		{
			if (i + 1 < (int)current.tracks.size()) seekTo(current.tracks[i + 1].at, now, 450);
			return;
		}
		if (i >= 0 && pos - current.tracks[i].at < 5) i--;		// near the start: the one before
		seekTo(i >= 0 ? current.tracks[i].at : 0, now, 450);
	}

	// Keeps the playing track in view, unless the list was scrolled by hand a moment ago
	void App::followTrack()
	{
		int i = trackAt(position());
		if (i == shownTrack) return;
		shownTrack = i;
		trackScroll = (i - 2) * lay::TrackH;
		clampScroll();
		changed();
	}

	// Some devices send Pause for both, so it also starts what it has stopped
	void App::media(MediaKey k, int64_t now)
	{
		if (k == MediaKey::Next || k == MediaKey::Previous) { skipTrack(k == MediaKey::Next ? 1 : -1, now); return; }
		bool on = active() && state != State::Paused;
		if (k != MediaKey::Play && !on && !mediaStopped) return;
		mediaStopped = on;
		toggle(now);
	}

	void App::soundBack(int64_t now)
	{
		if (state != State::Playing) return;		// whatever is opened next has sound by itself
		if (isLive) playLive(now);
		else connect(position(), now, true);
	}

	void App::suspend(int64_t now)
	{
		sound.slept();
		holdAt = visAt = touchAt = 0;
		vis.letGo();
		if (isLive) { if (active()) stop(); return; }
		if (!active()) return;
		listen(now, true);
		resumeAt = position();
		stop();			// the connection does not survive the sleep; Play goes on from here
		(void)now;
	}

	// ---- time

	void App::tick(int64_t now)
	{
		if (state == State::Playing && !isLive) heardFor += std::min<int64_t>(1000, std::max<int64_t>(0, now - lastTick)) / 1000.0;
		lastTick = now;
		if (holdAt && now - holdAt >= HoldMs)
		{
			holdAt = 0;
			if (holdBtn == Btn::A) hold(now);
			else togglePicks();
		}
		if (visAt && now - visAt >= HoldMs) { visAt = 0; visualKey(3); }
		if (vis.tick(now)) changed();
		if (touchAt && drag == Drag::Press && now - touchAt >= HoldMs)
		{
			// A finger held on a row, or on the name of the set that plays
			touchAt = 0;
			int i = rows() && !inPlayer && lay::list.has(downX, downY) ? (int)((downY - lay::list.y + rows()->scroll) / lay::RowH) : -1;
			if (!menu && !askQuit && visualAt(downX, downY) == 1) { drag = Drag::None; visualKey(3); }
			else if (canHold() && (inPlayer ? lay::setTitle.has(downX, downY) : i >= 0 && i < rowCount()))
			{
				if (!inPlayer) rows()->cursor = i;
				drag = Drag::None;
				hold(now);
			}
		}
		refreshMine();
		if (noteUntil && now >= noteUntil) { noteUntil = 0; changed(); }
		if (sound.tick(now)) changed();
		if (player.waiting() != waited) { waited = !waited; changed(); }
		SiteAnswer a;
		while (site.poll(a))
		{
			if (a.type == SiteAnswer::LiveNow)
			{
				if (a.err == Err::None)
				{
					bool first = !liveKnown;
					live = a.live;
					liveKnown = true;
					if (first && tab == Tab::Calendar) showDay(today(time(nullptr)), time(nullptr));
				}
				else if (!liveKnown) liveAsked = now - 9 * 60000;	// try again in a minute
				changed();
				continue;
			}
			if (a.type == SiteAnswer::Sets ? answerSets(a) : answerNames(a)) changed();
		}
		if (searchAt && now >= searchAt) { searchAt = 0; runSearch(trim(query).size() == 1); }		// one letter alone finds too much
		if (now - liveAsked > 10 * 60000) askLive(now);

		PlayerEvent e;
		while (player.poll(e))
		{
			if (e.req != req) continue;
			if (e.type == PlayerEvent::Started) { state = State::Playing; opened = now; goodSince = now; if (noteUntil > now + 6000) noteUntil = now + 6000; target = seekAt ? target : -1; changed(); }
			else { fail(e.err, now); break; }
		}
		if (state == State::Connecting && now - opened > FirstPicture) fail(Err::Timeout, now);
		if (state == State::Playing)
		{
			int64_t quiet = player.clockMs() - player.lastOutput();
			if (quiet > Stall && now - opened > Stall) fail(Err::Stalled, now);
			else if (goodSince && now - goodSince > 30000) retries = 0;
		}
		if (state == State::Waiting && retryAt && now >= retryAt) connect(isLive ? 0 : resumeAt, now, false);

		if (target >= 0 && seekAt && now >= seekAt && drag != Drag::Bar)
		{
			seekAt = 0;
			retries = 0;
			double t = target;
			connect(t, now, true);
			target = t;
		}

		if (fling && drag == Drag::None)
		{
			double dt = std::min<int64_t>(50, now - flingAt) / 1000.0;
			flingAt = now;
			Rows* r = rows();
			double before = r ? r->scroll : 0;
			if (r) r->scroll += fling * dt;
			fling *= std::pow(0.05, dt);
			clampScroll();
			if (!r || std::fabs(fling) < 20 || r->scroll == before) fling = 0;
			changed();
		}
		if (SetList* l = inPlayer ? nullptr : setList()) if (!l->sets.empty() && l->err == Err::None && l->scroll + lay::list.h + 5 * lay::RowH > (double)l->sets.size() * lay::RowH) loadMore(*l, false);
		if (inPlayer && !current.tracks.empty() && now - trackTouched > 8000) followTrack();

		int64_t second = isLive ? time(nullptr) / 60 : (int64_t)position();
		if (second != lastSecond) { lastSecond = second; listen(now, false); changed(); }
	}

	// ---- the visuals

	void App::visualKey(int i)
	{
		if (!visualsOk || !active() || (i && !visuals)) return;
		if (i == 1) vis.plan.step(1);
		else if (i == 3) { vis.open(); menu = false; drag = Drag::None; fling = 0; }
		else
		{
			bool& what = i ? visualFull : visuals;
			what = !what;
			visualRev++;
		}
		changed();
	}

	int App::visualAt(int x, int y) const
	{
		if (!visualsOk || !active() || (!inPlayer && (tab != Tab::Live || slotOpen))) return -1;
		if (!inPlayer && !visuals) return lay::visualLiveOff.has(x, y) ? 0 : -1;
		for (int i = 0; i < (visuals ? 4 : 1); i++) if ((inPlayer ? lay::visualSet : lay::visualLive)[i].has(x, y)) return i;
		return -1;
	}

	// ---- buttons

	void App::button(Btn b, int64_t now, bool repeat)
	{
		holdAt = visAt = 0;
		if (!repeat && ((b == Btn::A && canHold()) || (b == Btn::Y && canPick() && !inNames()))) { holdAt = now; holdBtn = b; return; }
		if (b == Btn::R2 && canVisuals() && showVisuals() && active()) { if (!repeat) visAt = now; return; }
		press(b, now, repeat);
	}

	void App::release(Btn b, int64_t now)
	{
		if (vis.shown()) { vis.release(b, now); changed(); }
		if (b == Btn::R2 && visAt) { visAt = 0; press(b, now, false); return; }
		if (!holdAt || b != holdBtn) return;
		holdAt = 0;
		press(b, now, false);
	}

	void App::press(Btn b, int64_t now, bool repeat)
	{
		if (b == Btn::Home)		// from anywhere; once more to stay
		{
			if (repeat) return;
			askQuit = !askQuit;
			vis.letGo();
			drag = Drag::None;
			fling = 0;
			changed();
			return;
		}
		if (askQuit)
		{
			if (repeat) return;
			if (b == Btn::A) quit = true;
			else if (b == Btn::B) askQuit = false;
			changed();
			return;
		}
		if (sound.page() != Sound::Page::Shut)
		{
			if (b == Btn::Start) { if (!repeat) toggle(now); }
			else sound.button(b, now, repeat);
			changed();
			return;
		}
		if (vis.shown())
		{
			if (b == Btn::Start) { if (!repeat) toggle(now); }
			else if (b == Btn::L2) { if (!repeat) { vis.shut(); visualKey(0); } }
			else vis.button(b, now, repeat);
			changed();
			return;
		}
		if (menu)
		{
			if (b == Btn::Start) { if (!repeat) toggle(now); }
			else if (!repeat || b == Btn::Up || b == Btn::Down) menuButton(b, now);
			changed();
			return;
		}
		if (b == Btn::X && !repeat && hasSoundKey()) { sound.open(); changed(); return; }
		if (b == Btn::L2 || b == Btn::R2) { if (!repeat) visualKey(b == Btn::R2); return; }
		if (b == Btn::Y && !repeat && (inPlayer || tab == Tab::Live)) { if (showVisuals()) visualKey(2); else fill = !fill; changed(); return; }
		if (b == Btn::Start && !repeat) { toggle(now); return; }
		if (inPlayer)
		{
			switch (b)
			{
			case Btn::A: if (!repeat) toggle(now); break;
			case Btn::B: case Btn::Select: if (!repeat) { inPlayer = false; clampScroll(); changed(); } break;
			case Btn::Left: seekBy(-30, now); break;
			case Btn::Right: seekBy(30, now); break;
			case Btn::L: if (!repeat) skipTrack(-1, now); break;
			case Btn::R: if (!repeat) skipTrack(1, now); break;
			case Btn::Up: case Btn::Down:
				trackScroll += (b == Btn::Up ? -2 : 2) * lay::TrackH;
				trackTouched = now;
				clampScroll();
				changed();
				break;
			default: break;
			}
			return;
		}
		if (tab == Tab::Search && typing && b != Btn::L && b != Btn::R && b != Btn::Select) { searchButton(b, now, repeat); return; }
		if (repeat && b != Btn::Up && b != Btn::Down && b != Btn::Left && b != Btn::Right) return;
		if (b == Btn::Select && !isLive) { slotOpen = false; openPlayer(); return; }
		if (b == Btn::Select) { if (waiting()) { slotOpen = false; goOn(now); } return; }
		if (slotOpen)
		{
			int64_t clock = time(nullptr);
			if (b == Btn::A && slot.start <= clock && clock < slot.end) { slotOpen = false; if (!isLive || !active()) playLive(now); setTab(Tab::Live); }
			else if (b == Btn::A || b == Btn::B) slotOpen = false;
			changed();
			return;
		}
		if (b == Btn::X)
		{
			setTab(Tab::Search);
			typing = true;
			picked[2] = false;
			changed();
			return;
		}
		if (b == Btn::L || b == Btn::R) { setTab((Tab)std::max(0, std::min(Tabs - 1, (int)tab + (b == Btn::L ? -1 : 1)))); return; }
		if (b == Btn::B)
		{
			if (tab == Tab::Search) { if (picked[2]) picked[2] = false; else typing = true; fling = 0; }
			else if (tab == Tab::Mine) { if (picked[3]) picked[3] = false; else askQuit = true; fling = 0; clampScroll(); }
			else if (setList() && tab != Tab::Sets) { picked[which()] = false; fling = 0; if (names[which()].names.empty()) loadNames(which()); }
			else askQuit = true;
			changed();
			return;
		}
		if (tab == Tab::Live)
		{
			if (b == Btn::A) { if (isLive && active()) stop(); else playLive(now); }
			return;
		}
		switch (b)
		{
		case Btn::Up: moveCursor(-1); break;
		case Btn::Down: moveCursor(1); break;
		case Btn::Left: case Btn::Right:
		{
			int d = b == Btn::Left ? -1 : 1;
			if (tab == Tab::Calendar) moveDay(d);
			else if (tab == Tab::Search && !picked[2]) setScope(scope + d);
			else if (tab == Tab::Mine && !picked[3]) setMine(mine + d);
			else if (inNames() && rowCount())
			{
				// To the first name of this letter, or of the letter before; or of the next one
				const auto& n = nameList().names;
				int c = std::min(nameList().cursor, (int)n.size() - 1), l = letterOf(n[c].name);
				if (d > 0) { while (c < (int)n.size() && letterOf(n[c].name) == l) c++; if (c < (int)n.size()) toLetter(letterOf(n[c].name)); }
				else if (c > 0) toLetter(letterOf(n[c - 1].name));
			}
			else moveCursor(5 * d);
			break;
		}
		case Btn::Y:
			if (SetList* l = setList(); l && l->fromSite()) { l->newest = !l->newest; loadMore(*l, true); }
			else if (inNames()) togglePicks();
			break;
		case Btn::A: activate(now); break;
		default: break;
		}
	}

	// ---- touch

	void App::touch(Touch t, int x, int y, int64_t now)
	{
		if (sound.page() != Sound::Page::Shut && !askQuit)
		{
			if (t == Touch::Down) drag = Drag::None;
			sound.touch(t, x, y, now);
			changed();
			return;
		}
		if (vis.shown() && !askQuit)
		{
			if (t == Touch::Down) drag = Drag::None;
			vis.touch(t, x, y, now);
			changed();
			return;
		}
		if (t == Touch::Down)
		{
			downX = x; downY = lastY = y;
			moveAt = touchAt = now;
			holdAt = 0;
			fling = 0;
			drag = Drag::Press;
			if (menu) return;
			if (inPlayer && !askQuit && lay::barTouch.has(x, y) && length() > 0) drag = Drag::Bar;
			if (!inPlayer && !askQuit && tab == Tab::Search && typing && lay::keys.has(x, y))
			{
				// Keys work when the finger lands, so that fast typing is not lost
				drag = Drag::None;
				pad.col = std::min(lay::KeyCols - 1, (x - lay::keys.x) * lay::KeyCols / lay::keys.w);
				pad.row = std::min(lay::KeyRows - 1, (y - lay::keys.y) / lay::KeyH);
				pressKey(pad.key(), now);
				changed();
				return;
			}
			if (!inPlayer && !askQuit && tab != Tab::Search && tab != Tab::Mine && inNames() && rowCount() && lay::list.has(x, y) && x >= 640 - lay::IndexW) drag = Drag::Letters;
		}
		if (drag == Drag::Bar)
		{
			seekTo((double)(x - lay::bar.x) / lay::bar.w * length(), now, 0);
			if (t == Touch::Up) drag = Drag::None;
			return;
		}
		if (drag == Drag::Letters)
		{
			int l = std::max(0, std::min(26, (y - lay::list.y) * 27 / lay::list.h));
			if (l != letter) { letter = l; toLetter(l); }
			if (t == Touch::Up) { drag = Drag::None; letter = -1; changed(); }
			return;
		}
		if (t == Touch::Move && drag != Drag::None)
		{
			if (std::abs(x - downX) > 10 || std::abs(y - downY) > 10) touchAt = 0;
			if (menu) return;
			if (drag == Drag::Press && std::abs(y - downY) > 10 && !askQuit)
			{
				if (inPlayer && lay::tracks.has(downX, downY)) drag = Drag::Tracks;
				else if (!inPlayer && !slotOpen && rows() && lay::list.has(downX, downY)) drag = Drag::List;
			}
			if (drag == Drag::List || drag == Drag::Tracks)
			{
				(drag == Drag::List && rows() ? rows()->scroll : trackScroll) += lastY - y;
				if (drag == Drag::List && now > moveAt) fling = 0.6 * fling + 0.4 * (lastY - y) * 1000.0 / (now - moveAt);
				trackTouched = now;
				moveAt = now;
				lastY = y;
				clampScroll();
				changed();
			}
			return;
		}
		if (t != Touch::Up) return;
		touchAt = 0;
		Drag was = drag;
		drag = Drag::None;
		flingAt = now;
		if (now - moveAt > 80) fling = 0;
		if (was != Drag::Press) return;

		x = downX; y = downY;		// a tap counts where the finger went down
		if (askQuit)
		{
			if (lay::yes.has(x, y)) quit = true;
			else if (lay::no.has(x, y)) askQuit = false;
			changed();
			return;
		}
		if (menu) { menuTouch(x, y, now); changed(); return; }
		if (int i = visualAt(x, y); i >= 0) { visualKey(i); return; }
		if (inPlayer)
		{
			if (lay::back.has(x, y)) button(Btn::B, now);
			else if (lay::setStar.has(x, y)) { library.toggle(current); changed(); }
			else if (hasSoundKey() && lay::setSound.has(x, y)) button(Btn::X, now);
			else if (lay::play.has(x, y)) toggle(now);
			else if (lay::rew.has(x, y)) seekBy(-30, now);
			else if (lay::fwd.has(x, y)) seekBy(30, now);
			else if (lay::tracks.has(x, y))
			{
				int i = (int)((y - lay::tracks.y + trackScroll) / lay::TrackH);
				if (i >= 0 && i < (int)current.tracks.size()) { trackTouched = now; seekTo(current.tracks[i].at, now, 0); }
			}
			return;
		}
		for (int i = 0; i < Tabs; i++) if (lay::tab[i].has(x, y))
		{
			slotOpen = false;
			if (tab == (Tab)i && tab == Tab::Search) { typing = true; picked[2] = false; }
			else if (tab == (Tab)i && setList() && i != (int)Tab::Sets && (tab != Tab::Mine || picked[3])) button(Btn::B, now);	// again on Shows or Artists: back to the names
			setTab((Tab)i);
			changed();
			return;
		}
		if (tab == Tab::Search && !picked[2])
		{
			for (int i = 0; i < 3; i++) if (lay::scope[i].has(x, y)) { setScope(i); return; }
			if (typing)
			{
				if (lay::wipe.has(x, y) && !query.empty()) { query.clear(); edited(now); }
				return;
			}
			if (lay::words.has(x, y)) { typing = true; changed(); return; }
		}
		if (tab == Tab::Live && waiting() && lay::miniTrash.has(x, y)) { library.setAside(); changed(); return; }
		if (tab == Tab::Live && waiting() && lay::mini.has(x, y)) { goOn(now); return; }
		if (tab == Tab::Mine && !picked[3])
			for (int i = 0; i < 4; i++) if (lay::mine[i].has(x, y)) { setMine(i); return; }
		if (!isLive || tab != Tab::Live)
		{
			if (lay::miniKey.has(x, y)) { toggle(now); return; }
			if (lay::mini.has(x, y)) { slotOpen = false; if (isLive) setTab(Tab::Live); else openPlayer(); changed(); return; }
		}
		if (slotOpen) { if (lay::headBack.has(x, y)) button(Btn::B, now); return; }
		if (tab == Tab::Live && hasSoundKey() && lay::liveSound.has(x, y)) { button(Btn::X, now); return; }
		if (tab == Tab::Live) { if (lay::livePlay.has(x, y)) press(Btn::A, now, false); return; }
		if (tab == Tab::Calendar)
		{
			if (lay::dayBack.has(x, y)) { moveDay(-1); return; }
			if (lay::dayOn.has(x, y)) { moveDay(1); return; }
		}
		else if (setList() && setList()->fromSite())
		{
			bool page = tab != Tab::Sets;
			if (page && lay::star.has(x, y)) { starPage(); return; }
			if ((page ? lay::pagePicks : lay::picks).has(x, y)) { togglePicks(); return; }
			if ((page ? lay::pageOrder : lay::order).has(x, y)) { press(Btn::Y, now, false); return; }
			if (page && lay::headBack.has(x, y)) { button(Btn::B, now); return; }
		}
		else if (canPick() && lay::picks.has(x, y)) { togglePicks(); return; }
		if (lay::list.has(x, y) && rows())
		{
			int i = (int)((y - lay::list.y + rows()->scroll) / lay::RowH), n = rowCount();
			if (i < n && tab == Tab::Mine && !picked[3] && !mine && x >= 640 - lay::TrashW && !gone(i))
			{
				rows()->cursor = i;
				discard(std::string(mineSets[0].sets[i].id));
				refreshMine();
				changed();
			}
			else if (i < n) { rows()->cursor = i; activate(now); }
			else if (setList() && setList()->err != Err::None) loadMore(*setList(), false);
			else if (inNames() && nameList().err != Err::None) { rows()->cursor = 0; activate(now); }
		}
	}

	// ---- texts

	const Slot* App::onAir(int64_t clock) const
	{
		const Slot* r = nullptr;		// all-day entries are the fallback behind a show in the same hours
		for (auto& s : live.slots)
			if (s.start <= clock && clock < s.end && (!r || s.end - s.start <= r->end - r->start)) r = &s;
		return r;
	}

	std::string App::nowTitle(int64_t clock) const
	{
		if (!isLive) return current.title;
		const Slot* s = onAir(clock);
		return s ? s->name : "The Lot Radio, live";
	}

	std::string App::stateText() const
	{
		if (!sound.notice().empty() && (state == State::Playing || state == State::Paused || state == State::Connecting)) return sound.notice();
		switch (state)
		{
		case State::Playing: return waited ? "Starting on " + sound.name() + "..." : "";
		case State::Connecting: return seeking() ? "Going to " + clockText(target) : "Connecting...";
		case State::Paused: return "Paused";
		case State::Waiting: return "Connection lost. Trying again...";
		case State::Failed: return errText(playErr);
		case State::Ended: return "The set has ended";
		case State::Stopped: return "Stopped";
		}
		return "";
	}
}
