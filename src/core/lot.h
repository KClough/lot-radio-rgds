// What thelotradio.com sends, turned into plain data. No network here, so it can be tested on its own.
//
// The site has no public API. Its pages call "server actions": a POST to a page with a Next-Action header holding an ID that
// changes when the site is updated. The IDs are looked up by name in the site's own scripts (findAction).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace ba
{
	struct Track { double at = 0; std::string title, artist; };		// at: seconds into the set

	struct Set
	{
		std::string id, title, url;		// url is empty when there is no recording yet
		std::string when;				// "Dec 23, 2026, 10 PM", New York time as on the site
		std::string artists, genres, location, show, showKey;	// showKey: as in Name, empty when the site names no show
		double length = 0;				// seconds, 0 when not known
		std::vector<Track> tracks;		// in order of time
		std::vector<std::string> artistKeys;	// as in Name. A set without an artist belongs to the artists of its show; the site's own filter does it that way
		int64_t start = 0;				// Unix seconds, 0 when not known
	};

	struct SetPage { std::vector<Set> sets; int total = 0; std::string next; };	// next: empty at the end

	// A show or an artist. key: the name exactly as the site has it, which is what its filter compares with
	struct Name { std::string name, key, note; int sets = 0, picks = 0; };		// sets: 0 when not known. picks: staff picks, only in the list of shows that have some
	struct NamePage { std::vector<Name> names; int total = 0; };
	enum class Kind { All, Show, Artist, Search, Mine };		// Search: sets that match some words, best first. Mine: kept on the card, not asked for

	// Unix seconds; when and day (2026-12-25) in New York time, which is offset seconds from UTC
	struct Slot { std::string name, when, day, about; int64_t start = 0, end = 0; int offset = 0; };
	struct Live { std::string url; std::vector<Slot> slots; };

	// The answer is a series of rows; the result is row 1
	bool actionResult(const std::string& body, std::string& json, const std::string& row = "1");
	bool readSets(const std::string& body, SetPage& out);
	bool readLive(const std::string& body, Live& out);
	bool readNames(const std::string& body, NamePage& out);		// the list of shows or of artists
	bool readCounts(const std::string& body, NamePage& out);	// the names with the most sets
	std::string setsRequest(const std::string& cursor, bool newestFirst, int limit, Kind kind = Kind::All, const std::string& key = "", bool picks = false);	// picks: staff picks only
	std::string namesRequest(int limit, int skip, bool residents);
	std::string countsRequest(Kind kind);
	std::string searchRequest(const std::string& words, int limit, int skip);
	void countPicks(std::vector<Name>& shows, const std::vector<Set>& picks);		// adds them to the numbers of their shows
	std::string picksText(const std::vector<Name>& shows, int64_t clock);			// to keep the numbers for a day
	bool readPicks(const std::string& text, int64_t clock, std::vector<Name>& shows);	// false when they are older, or broken
	// Adds to a list that is kept in order of letterOf and name
	void mergeNames(std::vector<Name>& list, const std::vector<Name>& more);
	std::string shown(const std::string& s);			// without what the fonts cannot draw
	int letterOf(const std::string& name);			// 0 for digits and signs, 1-26 for A-Z
	std::string dayText(const std::string& day);	// "2026-12-25": Fri, Dec 25, 2026
	std::string plainText(const std::string& html);	// lines of text; those with only a link are left out

	std::vector<std::string> scriptPaths(const std::string& html);
	std::string findAction(const std::string& script, const std::string& name);	// the ID, or empty

	int64_t parseTime(const std::string& iso);		// "2026-12-24T03:15:10.000Z" or with an offset; 0 when wrong
	std::string clockText(double seconds);			// 1:02:03 or 4:05
	std::string lengthText(double seconds);			// 1 h 55 min
	std::string hourText(int hour, int minute);		// 10 PM, 9:30 AM
}
