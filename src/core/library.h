// What is kept for the listener: the sets that were heard and how far, and the favorites. No network, no drawing.
//
// library.json holds everything and is written when something is added or taken away. place.json holds only the place in the
// set that is on; it is small, so it can be written every few seconds.
#pragma once
#include "lot.h"
#include <memory>

namespace ba
{
	struct Heard { Set set; double pos = 0; bool done = false; int64_t at = 0; bool gone = false, aside = false; };		// at: unix seconds. aside: not offered on Live until it is heard again
	template<class T> struct Favorite { T item; bool gone = false; };

	// Entries that are taken away stay as "gone" until tidy(), so that they can be put back. They are not saved
	class Library
	{
	public:
		static constexpr int Most = 100;
		static constexpr double Started = 30, Rewind = 5;

		explicit Library(const std::string& folder);
		~Library();								// waits until everything is on the card
		std::vector<Heard> recent;				// the last one first
		std::vector<Favorite<Set>> sets;		// the last one first
		std::vector<Favorite<Name>> shows, artists;		// A to Z

		const Heard* find(const std::string& id) const;		// not the ones that are gone
		const Heard* unfinished() const;		// the last one, or null
		double resumeAt(const std::string& id) const;	// 0: from the start
		static bool nearEnd(double pos, double length);

		void heard(const Set& s, double pos, double length, int64_t clock);	// adds it, or moves it to the front
		void finished(const std::string& id);
		void savePlace();
		void setAside();						// nothing to go on with on Live. The sets stay in recent, with their places
		void remove(const std::string& id);
		void putBack(const std::string& id);
		void clear();

		bool has(const std::string& set) const;
		bool has(Kind kind, const std::string& key) const;		// Show or Artist
		void toggle(const Set& s);
		void toggle(Kind kind, const Name& n);
		void refresh(Kind kind, const std::vector<Name>& names);	// newer notes and numbers of sets
		void tidy();
		void save() const;						// returns at once; a thread of its own writes
		void flush() const;						// waits for it
		unsigned revision = 1;			// changes when a list does, not with every second played

	private:
		void load();
		std::vector<Favorite<Name>>& names(Kind k) { return k == Kind::Artist ? artists : shows; }
		std::string file, place;
		struct Writer;
		std::unique_ptr<Writer> writer;
	};
}
