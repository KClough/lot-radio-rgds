// Asks thelotradio.com for the archive and the live schedule, on its own thread.
#pragma once
#include "core/errors.h"
#include "core/index.h"
#include "core/lot.h"
#include <memory>
#include <string>

namespace ba
{
	struct SiteAnswer
	{
		enum Type { Sets, LiveNow, Names, Picked, AllNames } type = Sets;
		int tag = 0;			// as given with the question
		Err err = Err::None;
		SetPage page;
		NamePage names;
		Live live;
		std::shared_ptr<const Index> index;
	};

	class Site
	{
	public:
		Site(std::string caFile, std::string folder, std::string brought = "");	// brought: the index that comes with the app; folder: where the looked-up action IDs and the shows with staff picks are kept
		~Site();
		void askSets(int tag, const std::string& cursor, bool newestFirst, Kind kind = Kind::All, const std::string& key = "", bool picks = false);
		void askIndex();				// all shows and artists: at once what is known, and again when new sets were counted. For the next six hours it asks nobody
		void askPicked(int tag);		// the shows with staff picks. Takes a few seconds, once a day
		void askSearch(int tag, Kind kind, const std::string& words);	// shows or artists; the first MostFound
		static constexpr int MostFound = 100;
		void askLive();
		bool poll(SiteAnswer& a);
		void close();		// does not wait for a connection that cannot be interrupted

	private:
		struct Shared;
		std::shared_ptr<Shared> s;
	};
}
