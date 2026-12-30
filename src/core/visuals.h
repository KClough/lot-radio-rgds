// What the visuals show, and what comes next: engines, groups, favorites, the lock, the way back. Draws nothing and starts nothing.
// The same rules as in the Apple TV app (Engines.swift, Plays.swift, Shelves.swift)
#pragma once
#include "core/engines.h"
#include "core/json.h"
#include <map>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <vector>

namespace ba
{
	struct Pick		// one visual of one engine
	{
		Engine engine = Engine::MilkDrop;
		int number = 0;
		bool operator==(const Pick& o) const { return engine == o.engine && number == o.number; }
		bool operator!=(const Pick& o) const { return !(*this == o); }
		bool operator<(const Pick& o) const { return engine != o.engine ? engine < o.engine : number < o.number; }
	};

	// All MilkDrop presets in one file: a list of names and places, then the texts, each packed
	class Pack
	{
	public:
		bool open(const std::string& file);
		size_t size() const { return items.size(); }
		std::vector<std::string> names() const;
		std::string text(int i) const;		// empty when it can't be read
	private:
		struct Item { std::string name; uint32_t at, packed, size; };
		std::string file;
		uint32_t base = 0;
		std::vector<Item> items;
	};

	struct Shelf		// a group of visuals
	{
		std::string title;
		std::vector<int> members;		// also those of the inner ones
		std::vector<Shelf> inner;
		bool numbered = false;			// "Bank 3" and not "Lasers"
	};

	class Catalogue
	{
	public:
		void load(const std::string& share, const std::string& own);
		void learn(Engine e, const std::string& list);		// an engine's names, as listOf (light_synth.h) writes them. Empty: it can't run here
		void setMilk(std::vector<std::string> names, const std::string& folders);
		bool has(Engine e) const { return e == Engine::All || !part[(int)e].names.empty(); }
		std::vector<Engine> engines() const;				// that can run, without All
		int count(Engine e) const { return (int)part[(int)e].names.size(); }
		bool valid(const Pick& p) const { return p.engine != Engine::All && p.number >= 0 && p.number < count(p.engine); }
		const std::string& name(const Pick& p) const;
		bool hard(const Pick& p) const;						// flashes hard, as measured
		bool comes(const Pick& p) const;					// not left out: too dark, too slow, or flashing while that is limited
		std::vector<Pick> open(const std::vector<Pick>& a) const;		// those that come
		const std::vector<Shelf>& shelves(Engine e) const { return part[(int)e].shelves; }
		std::vector<Pick> find(const std::string& words) const;			// names that begin with it first
		std::string placeOf(const Pick& p) const;			// "MilkDrop, Dancer, Aurora"
		std::optional<Pick> named(Engine e, int number, const std::string& name) const;	// the number, or where that name is now

		Pack pack;						// MilkDrop's
		bool limit = true;				// the effects that flash hard are left out
		std::map<Pick, int> slow;		// too slow here: 1 and 2 are drawn with fewer dots, 3 is left out
	private:
		struct Part { std::vector<std::string> names; std::vector<char> comes, hard; std::vector<Shelf> shelves; };
		Part part[Engines];
	};

	struct Source		// what plays
	{
		enum Kind { Everything, Only, Favorites, List } kind = Everything;
		Engine engine = Engine::All;		// of Only and List. All: from several, that is favorites or found ones
		std::vector<std::string> path;		// the group, and the one in it
		std::string query, title;
		std::vector<Pick> picks;
	};

	class Plan
	{
	public:
		explicit Plan(Catalogue& c, unsigned seed = std::random_device{}()) : cat(c), chance(seed) {}
		void load(const Json& j);			// after the catalogue
		void save(Json& j) const;

		// Buttons
		void begin();						// with the locked one, with what played before, or by chance
		void step(int by);					// 1 another one, -1 back. In a list: the next, the one before
		bool jump(int by);					// to the next or previous group. False: there are none here
		void flip(int by);					// to the next or previous engine
		void choose(Engine e);
		void lock(bool on);
		void favorite();					// the one on the screen: star or no star
		void setLimit(bool on);
		void play(const Source& s, std::optional<Pick> first = {});
		Source source(Source::Kind k, Engine e, const std::vector<std::string>& path = {}) const;	// a group, or the whole engine
		Source favorites(Source::Kind k) const;
		Source found(const std::string& words) const;
		void browse();						// from now on only look() changes the picture
		void look(const Pick& p);
		void leave();						// without a choice: the one from before again

		// News from the engines
		void ready(Engine e);				// it was started
		void lost(Engine e);				// it does not start, or it stopped for good
		void over();						// the time of this visual is up
		void leaves();						// it can't stay: black, or too slow
		void imported(Engine e) { broken.erase(e); made.erase(e); changed(); }

		// What to do and to show
		std::optional<Pick> now() const { return at >= 0 ? std::optional<Pick>(past[at]) : std::nullopt; }
		std::optional<Engine> coming() const { return waiting ? std::optional<Engine>(waiting->pick.engine) : std::nullopt; }	// gets ready
		bool stays() const { return locked || browsing || plays.kind == Source::List; }		// nothing comes by itself
		Engine engine() const { return chosen; }
		bool isLocked() const { return locked; }
		bool isBroken(Engine e) const { return broken.count(e); }
		const Source& what() const { return plays; }
		const std::vector<Pick>& stars() const { return favs; }
		bool starred(const Pick& p) const;
		struct Place { std::string words; int at = 0, of = 0; };
		std::optional<Place> place() const;	// "Lasers, 2 of 6"
		std::string words() const;			// what plays; empty for everything
		unsigned revision = 0;				// something to draw or to save has changed
		unsigned turn = 0;					// another visual begins

	private:
		struct Waiting { Pick pick; bool jumped; };
		struct Deck { unsigned seed = 0; int at = -1; std::vector<int> order; };		// each visual once before one comes again
		struct Rack { std::vector<const Shelf*> open; int now; };
		void changed() { revision++; }
		void free();
		void next();
		void wander(int by);
		void onward();
		void show(const Pick& p, bool jump = false);		// as soon as its engine is there
		void add(const Pick& p, bool jump);
		int draw(Engine e);
		Engine lot();
		std::optional<Rack> rack() const;
		int luck(size_t n) { return (int)(chance() % n); }

		Catalogue& cat;
		std::mt19937 chance;
		Engine chosen = Engine::MilkDrop;
		Source plays;
		std::vector<Pick> favs, past;
		int at = -1, way = 0;				// way: where left or right was going, 0 when chance chose
		bool locked = false, browsing = false, jumped = false;
		std::optional<Pick> resume;			// what was locked, or the place in a list, when the app was closed
		std::optional<std::pair<std::vector<Pick>, int>> before;		// what was there when Browse opened
		std::optional<Waiting> waiting;
		std::set<Engine> made, broken;
		std::map<Engine, int> last;			// what each engine showed last
		Deck decks[Engines];
	};
}
