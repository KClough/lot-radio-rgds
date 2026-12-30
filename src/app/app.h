// What the app does with buttons, touches, answers from the site and events from the player. Draws nothing.
#pragma once
#include "app/visual_page.h"
#include "core/input.h"
#include <algorithm>
#include "core/keys.h"
#include "core/layout.h"
#include "core/library.h"
#include "core/lot.h"
#include "core/sound.h"
#include "player/player.h"
#include "player/site.h"

namespace ba
{
	enum class Tab { Mine, Live, Sets, Shows, Artists, Calendar, Search };
	constexpr int Tabs = 7;
	enum class State { Stopped, Connecting, Playing, Paused, Waiting, Failed, Ended };

	// Bottom screen, used for drawing and for touches
	namespace lay
	{
		constexpr int RowH = 60, TrackH = 34, IndexW = 36;
		constexpr Rect tab[Tabs] = {{0, 0, 54, 48}, {54, 0, 88, 48}, {142, 0, 88, 48}, {230, 0, 99, 48}, {329, 0, 122, 48}, {451, 0, 133, 48}, {584, 0, 56, 48}};
		constexpr Rect head{0, 48, 640, 34}, order{484, 48, 156, 34}, picks{324, 48, 144, 34}, mine[4] = {{0, 48, 160, 34}, {160, 48, 160, 34}, {320, 48, 160, 34}, {480, 48, 160, 34}}, headBack{0, 48, 396, 34}, dayBack{0, 48, 200, 34}, dayOn{440, 48, 200, 34};
		constexpr Rect star{396, 48, 64, 34}, pagePicks{460, 48, 80, 34}, pageOrder{540, 48, 100, 34};		// on the page of a show or artist
		constexpr Rect list{0, 82, 640, 300}, mini{0, 382, 640, 62}, miniKey{568, 386, 60, 54}, miniTrash{500, 386, 60, 54}, hints{0, 446, 640, 34};
		// Search: what is looked for, the words, and the keys. Columns are half a key wide
		constexpr Rect scope[3] = {{240, 48, 130, 34}, {370, 48, 125, 34}, {495, 48, 145, 34}}, words{0, 48, 240, 34};
		constexpr Rect field{12, 88, 616, 46}, wipe{572, 88, 56, 46}, keys{4, 142, 632, 300};
		constexpr int KeyRows = KeyPad::Rows, KeyCols = KeyPad::Cols, KeyH = 60;
		constexpr int TrashW = 60;		// at the right end of the rows of Recent
		constexpr Rect livePlay{220, 212, 200, 64};
		constexpr Rect back{0, 0, 130, 48}, setStar{140, 4, 64, 40}, setTitle{0, 48, 640, 60}, bar{28, 136, 584, 8}, barTouch{8, 112, 624, 48};
		constexpr Rect rew{112, 176, 110, 56}, play{265, 176, 110, 56}, fwd{418, 176, 110, 56};
		constexpr Rect tracks{0, 250, 640, 192};
		// The visuals: on or off, the next one, the size, their page. On Live there is no room for the size
		constexpr Rect visualSet[4] = {{8, 176, 96, 56}, {416, 4, 104, 40}, {528, 4, 104, 40}, {304, 4, 104, 40}}, visualLive[4] = {{8, 212, 64, 64}, {76, 212, 64, 64}, {0, 0, 0, 0}, {144, 212, 64, 64}}, visualLiveOff{8, 212, 200, 64};
		constexpr Rect liveSound{180, 160, 280, 42}, setSound{540, 176, 92, 56};
		constexpr Rect yes{100, 250, 200, 60}, no{340, 250, 200, 60};
	}

	// A list on the bottom screen: which row is selected, and how far it is scrolled
	struct Rows { int cursor = 0; double scroll = 0; };

	struct SetList : Rows
	{
		Kind kind = Kind::All;
		std::string key, title;		// the show or artist
		Name from;					// the same, as it was in the list of names
		std::vector<Set> sets;
		int total = 0, tag = 0;
		bool newest = true, picks = false, loading = false, asked = false;		// picks: staff picks only
		Err err = Err::None;
		std::string next;
		bool fromSite() const { return kind != Kind::Search && kind != Kind::Mine; }	// it can be in another order, and only the staff picks
	};

	struct NameList : Rows
	{
		std::vector<Name> names;
		int total = 0, tag = 0, skip = 0;
		bool loading = false, done = false;
		Err err = Err::None;
	};

	class App
	{
	public:
		App(Player& p, Site& s, Sound& o, Library& l, VisualPage& v) : sound(o), vis(v), library(l), player(p), site(s) {}
		void start(int64_t now);
		void tick(int64_t now);
		void button(Btn b, int64_t now, bool repeat = false);
		void release(Btn b, int64_t now);	// A acts when it is let go, where holding it does something else
		void touch(Touch t, int x, int y, int64_t now);
		void finish();					// before the app closes
		void media(MediaKey k, int64_t now);
		void soundBack(int64_t now);	// a stream that began without sound can have it now
		void suspend(int64_t now);		// lid closed or the handheld slept

		// For drawing
		Sound& sound;					// where the sound goes, and its pages
		VisualPage& vis;				// the page of the visuals, and what they show. Holding R2 opens it
		Library& library;
		Tab tab = Tab::Live;
		bool inPlayer = false, askQuit = false, quit = false, fill = false;
		SetList all, chosen[4];			// chosen: the sets of the show or artist that was picked, in Shows, Artists, Search and Mine
		NameList names[2];				// shows, artists
		std::shared_ptr<const Index> index;	// where they come from
		bool showPicks = false;			// Shows: only those with staff picks
		NameList pickNames;				// these
		bool picked[4] = {};			// the list of sets is on, not the names
		bool typing = true;				// Search: the keyboard is on, not the results
		std::string query;
		int scope = 0;					// Search: sets, shows or artists
		SetList found;
		int mine = 0;					// Mine: what was heard, or the favorite sets, shows or artists
		SetList mineSets[2];
		NameList mineNames[2];
		// The page behind a held A: what can be done with a set
		enum class Act { StarSet, StarShow, OpenShow, OpenArtist, FromStart, Remove, Clear };
		bool menu = false, askClear = false;
		int menuCursor = 0;
		Set menuSet;
		std::vector<Act> menuActs() const;
		int menuRow() const { return std::min(lay::RowH, lay::list.h / std::max(1, (int)menuActs().size())); }		// all fit
		double menuPlace() const;		// how far it was heard, 0 when that does not matter
		NameList hits[2];				// shows, artists
		KeyPad pad;
		Rows calendar;
		std::string day;				// the day of the calendar, 2026-12-25
		bool slotOpen = false;			// a programme of the calendar, on its own page
		Slot slot;
		int letter = -1;				// while a finger is on the letters next to the names
		double trackScroll = 0;
		Live live;
		bool liveKnown = false;
		bool isLive = true;				// what is or was playing
		Set current;
		State state = State::Stopped;
		Err playErr = Err::None;
		unsigned revision = 1;			// changes when the screens need drawing
		bool visuals = false, visualFull = false;	// visuals instead of the video, on the whole screen
		bool visualsOk = false;			// they work here. VisualShow sets it
		unsigned visualRev = 0;			// that choice was changed

		bool active() const { return state == State::Connecting || state == State::Playing || state == State::Paused || state == State::Waiting; }
		bool showVisuals() const { return visuals && visualsOk; }
		const char* fillText() const { return showVisuals() ? visualFull ? "Smaller" : "Fill screen" : fill ? "Whole picture" : "Fill screen"; }
		const char* fillShort() const { return (showVisuals() ? visualFull : fill) ? "Small" : "Fill"; }
		double position() const;		// where the bar stands: the target while seeking
		double length() const;
		bool seeking() const { return target >= 0; }
		// The video stands still because its data has not come
		bool loading() const { return state == State::Connecting || state == State::Waiting || (state == State::Playing && !waited && player.clockMs() - player.lastOutput() > 500 && lastTick - opened > 1000); }
		int trackAt(double pos) const;	// -1 before the first
		const Slot* onAir(int64_t clock) const;
		std::string nowTitle(int64_t clock) const;
		int which() const { return tab == Tab::Mine ? 3 : tab == Tab::Search ? 2 : tab == Tab::Artists; }		// for names, chosen and picked
		bool inNames() const { return tab == Tab::Mine ? mine >= 2 && !picked[3] : tab == Tab::Search ? !typing && scope && !picked[2] : (tab == Tab::Shows || tab == Tab::Artists) && !picked[which()]; }
		const NameList& nameList() const { return tab == Tab::Mine ? mineNames[mine == 3] : tab == Tab::Search ? hits[scope == 2] : tab == Tab::Shows && showPicks ? pickNames : names[tab == Tab::Artists]; }
		const SetList* setList() const;
		bool canPick() const;			// what is on can show the staff picks only
		bool gone(int row) const;		// Mine: taken away, but it can still be put back
		Kind kindOfNames() const { return tab == Tab::Artists || (tab == Tab::Search && scope == 2) || (tab == Tab::Mine && mine == 3) ? Kind::Artist : Kind::Show; }
		const Heard* waiting() const { return isLive ? library.unfinished() : nullptr; }	// the set to go on with after Live
		bool continued() const { return lastTick < noteUntil; }
		double startedAt() const { return noteAt; }
		std::vector<const Slot*> daySlots() const;
		std::string today(int64_t clock) const;		// in New York
		std::string stateText() const;	// empty while playing
		bool hasSoundKey() const { return sound.usable() && (inPlayer || tab == Tab::Live); }

	private:
		void changed() { revision++; }
		void press(Btn b, int64_t now, bool repeat);
		bool canHold() const;
		bool canVisuals() const { return !askQuit && !menu && sound.page() == Sound::Page::Shut && !vis.shown(); }
		void hold(int64_t now);
		void togglePicks();
		void fitPicks();
		void openMenu(const Set& s);
		void act(Act a, int64_t now);
		void menuButton(Btn b, int64_t now);
		void menuTouch(int x, int y, int64_t now);
		void starPage();				// the show or artist whose sets are listed
		void refreshMine();
		void setMine(int m);
		void listen(int64_t now, bool save);	// notes how far the set was heard
		void discard(const std::string& id);		// from Recent
		void goOn(int64_t now);			// with the last unfinished set
		SetList* setList() { return const_cast<SetList*>(((const App*)this)->setList()); }
		NameList& nameList() { return const_cast<NameList&>(((const App*)this)->nameList()); }
		void visualKey(int i);			// 0 visuals or video, 1 the next one, 2 the size, 3 their page
		int visualAt(int x, int y) const;	// which of them was touched, or -1
		void pressKey(int k, int64_t now);
		void edited(int64_t now);
		void runSearch(bool onlyClear = false);
		void showResults(int64_t now);
		void setScope(int s);
		void searchButton(Btn b, int64_t now, bool repeat);
		Rows* rows();
		int rowCount() const;
		void loadMore(SetList& l, bool again);
		void loadNames(int w);
		void choose(int w, const Name& n);
		void activate(int64_t now);
		void toLetter(int l);
		void moveDay(int d);
		void showDay(const std::string& d, int64_t clock);
		bool answerSets(SiteAnswer& a);
		bool answerNames(SiteAnswer& a);
		void askLive(int64_t now);
		void playLive(int64_t now);
		void playSet(Set s, int64_t now, bool fromStart = false);
		void connect(double at, int64_t now, bool keepPicture);
		void stop();
		void toggle(int64_t now);
		void seekBy(double d, int64_t now);
		void seekTo(double t, int64_t now, int delay);
		void skipTrack(int dir, int64_t now);
		void fail(Err e, int64_t now);
		void moveCursor(int d);
		void clampScroll();
		void setTab(Tab t);
		void openPlayer();
		void followTrack();

		Player& player;
		Site& site;
		uint64_t req = 0;
		int lastTag = 0, retries = 0, shownTrack = -2;
		double target = -1, resumeAt = 0;		// target: a seek not carried out yet, or not on screen yet
		int64_t seekAt = 0, opened = 0, lastTick = 0, retryAt = 0, goodSince = 0, pausedAt = 0, liveAsked = -1000000, lastSecond = -1;
		int64_t holdAt = 0, touchAt = 0;		// since when A or Y, or a finger is down, 0: not
		Btn holdBtn = Btn::None;
		int64_t visAt = 0;						// the same for R2
		double heardFor = 0, noteAt = 0;		// heardFor: seconds this set has played since it was opened
		int64_t noteUntil = 0, savedAt = 0, heardAt = 0;
		bool logging = false;					// off after the set that plays was removed from Recent
		unsigned mineSeen = 0;
		int64_t trackTouched = -100000, searchAt = 0;	// searchAt: when to look for the words typed so far
		std::string searched;
		bool mediaStopped = false;	// by the Bluetooth device's own button
		bool waited = false;		// for the AirPlay speaker, at the last look
		Tab before = Tab::Live;		// Search goes back there
		// dragging
		enum class Drag { None, Press, List, Tracks, Bar, Letters } drag = Drag::None;
		int downX = 0, downY = 0, lastY = 0;
		double fling = 0;
		int64_t flingAt = 0, moveAt = 0;
	};
}
