// All shows and artists with their numbers of sets, counted from the sets themselves: the site's own lists stop at a thousand
// names, leave some out and spell others in another way than its filter wants. The app brings a finished index and adds the
// new sets to it; after a month it reads all of them anew. The file is the one that the Apple TV app makes.
#pragma once
#include "lot.h"
#include <map>
#include <unordered_set>

namespace ba
{
	struct Index
	{
		double full = 0, read = 0, from = 0;	// Unix seconds. full: all sets were read; read: last look for new ones; from: the oldest of seen
		std::vector<std::string> seen;			// the newest sets that are counted. Some sets come late, with an old date
		std::vector<Name> names[2];				// shows, artists; in order of letterOf and name

		bool parse(const std::string& text);
		std::string text() const;
		// As the sets have it: a favorite or a search result can be spelled in another way
		const Name* exact(Kind k, const Name& n) const;
		void sort();
	};

	class Counting
	{
	public:
		static constexpr double Fresh = 6 * 3600, Month = 30 * 86400;
		Counting(const Index& old, double now);
		bool anew() const { return all; }
		bool add(const SetPage& p);				// newest first. True: the next page is wanted
		void notes(Kind k, const std::vector<Name>& from);	// residents and genres
		Index done(double now);
		int added() const { return fresh; }

	private:
		void one(int w, const std::string& key);
		Index base;
		bool all = false;
		int fresh = 0;
		std::unordered_set<std::string> known;
		std::map<std::string, Name> found[2];	// by key
		std::vector<std::pair<std::string, int64_t>> latest;
	};
}
