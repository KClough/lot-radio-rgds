// Asks thelotradio.com for the archive and the live schedule, on its own thread.
#pragma once
#include "core/errors.h"
#include "core/lot.h"
#include <memory>
#include <string>

namespace ba
{
	struct SiteAnswer
	{
		enum Type { Sets, LiveNow, Names, Residents, Counts, Picked } type = Sets;
		int tag = 0;			// as given with the question
		Err err = Err::None;
		SetPage page;
		NamePage names;
		Live live;
	};

	class Site
	{
	public:
		Site(std::string caFile, std::string folder);	// folder: where the looked-up action IDs and the shows with staff picks are kept
		~Site();
		void askSets(int tag, const std::string& cursor, bool newestFirst, Kind kind = Kind::All, const std::string& key = "", bool picks = false);
		void askNames(int tag, Kind kind, int skip);	// pageOf(kind) of them
		void askResidents(int tag);
		void askCounts(int tag, Kind kind);
		void askPicked(int tag);		// the shows with staff picks. Takes a few seconds, once a day
		void askSearch(int tag, Kind kind, const std::string& words);	// shows or artists; the first MostFound
		static constexpr int MostFound = 100;
		static constexpr int pageOf(Kind kind) { return kind == Kind::Show ? 100 : 200; }		// the site refuses to send very many shows at once
		static constexpr int MostNames = 1000;		// and gives no artists after the first thousand
		void askLive();
		bool poll(SiteAnswer& a);
		void close();		// does not wait for a connection that cannot be interrupted

	private:
		struct Shared;
		std::shared_ptr<Shared> s;
	};
}
