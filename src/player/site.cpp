#include "site.h"
#include "net.h"
#include "core/json.h"
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>
extern "C"
{
#include <libavformat/avformat.h>
#include <libavutil/time.h>
}

namespace ba
{
	namespace
	{
		const std::string Host = "https://www.thelotradio.com";

		// A question the site's pages ask. The ID is the one of the day this was written: when it is out of date the site
		// refuses it and it is looked up again
		struct Action { const char* name; const char* page; std::string id; int64_t lookedAt = 0; };
		enum { Episodes, LiveStreams, Shows, Artists, FindEpisodes, FindShows, FindArtists, Actions };
		constexpr int PageSize = 16;		// what the site itself asks for
		constexpr int PicksPage = 100, MostPicksPages = 50, IndexPage = 250, MostIndexPages = 100;
		constexpr int NamesPage = 100, MostNames = 1000;		// the site refuses to send very many shows at once, and gives no names after the first thousand
		constexpr size_t MaxBytes = 8 << 20;
		constexpr int64_t Limit = 25 * 1000000LL;
	}

	struct Site::Shared
	{
		struct Job { SiteAnswer::Type type; int tag; Kind kind; int action; std::string body; bool index = false; };
		std::string ca, file, picksFile, indexFile, brought;
		std::mutex m;
		std::condition_variable cv;
		std::deque<Job> jobs;
		std::deque<SiteAnswer> answers;
		std::atomic<bool> stop{false};
		int64_t born = 0;
		std::vector<Name> picked;			// shows with staff picks, while they are counted
		int picksPages = 0;
		std::shared_ptr<const Index> index;	// what is known
		std::unique_ptr<Counting> counting;	// while new sets are read
		int step = 0, indexPages = 0, namesSkip = 0;		// 0 sets, 1 shows, 2 artists, 3 residents
		int64_t indexAt = 0;				// last try
		Action actions[Actions] = {
			{"getEpisodes", "/the-index", "40bcf0c84ba7c4f8ba734ee89e00cd2406bb31adf2"},
			{"refreshLiveStreams", "/the-index", "003248f993916586d03fac1a368a643f1c76169277"},
			{"getShows", "/shows", "4025d2b26bdbc6868498301cfdfe1965c5e890b08a"},
			{"getArtists", "/artists", "c0b1b14d1fa3c25af6901352136b35491ba305d5d6"},
			{"searchEpisodes", "/search?q=a", "c076c622a62a82662669e9718e24e437c9a6e56af2"},
			{"searchShows", "/search?q=a", "c003dfbc2bd09e0a5eba8d703ef94ab6ce248e29f0"},
			{"searchArtists", "/search?q=a", "c088d9256956f305da3e736fbf2f764ce2f5550c2f"}};

		static int interrupted(void* p)
		{
			Shared* s = (Shared*)p;
			return s->stop || av_gettime_relative() - s->born > Limit;
		}

		// GET without an action, POST with one
		int fetch(const std::string& url, const std::string& action, const std::string& body, std::string& out)
		{
			out.clear();
			born = av_gettime_relative();
			AVDictionary* o = nullptr;
			netOptions(ca, &o);
			av_dict_set(&o, "protocol_whitelist", Protocols, 0);
			if (!action.empty())
			{
				static const char hex[] = "0123456789abcdef";
				std::string h;		// FFmpeg takes the body of a POST in hexadecimal
				for (unsigned char c : body) { h += hex[c >> 4]; h += hex[c & 15]; }
				av_dict_set(&o, "method", "POST", 0);
				av_dict_set(&o, "post_data", h.c_str(), 0);
				av_dict_set(&o, "headers", ("Next-Action: " + action + "\r\nAccept: text/x-component\r\nContent-Type: text/plain;charset=UTF-8\r\n").c_str(), 0);
			}
			AVIOInterruptCB cb{interrupted, this};
			AVIOContext* pb = nullptr;
			int r = avio_open2(&pb, url.c_str(), AVIO_FLAG_READ, &cb, &o);
			av_dict_free(&o);
			if (r < 0) return r;
			char buf[32768];
			while ((r = avio_read_partial(pb, (unsigned char*)buf, sizeof buf)) > 0)
			{
				out.append(buf, r);
				if (out.size() > MaxBytes) { r = AVERROR_INVALIDDATA; break; }
			}
			avio_closep(&pb);
			if (stop) return AVERROR_EXIT;
			return r == AVERROR_EOF || r == 0 ? 0 : r;
		}

		bool lookUp(int which)
		{
			Action& want = actions[which];
			if (want.lookedAt && av_gettime_relative() - want.lookedAt < 60 * 1000000LL) return false;	// not again and again
			std::string html, js, page = want.page;
			for (auto& x : actions) if (page == x.page) x.lookedAt = av_gettime_relative();
			if (fetch(Host + page, "", "", html) < 0) return false;
			std::vector<Action*> missing;
			for (auto& x : actions) if (page == x.page) missing.push_back(&x);
			bool found = false;
			for (auto& p : scriptPaths(html))
			{
				if (stop) return false;
				if (missing.empty()) break;
				if (fetch(Host + p, "", "", js) < 0) continue;
				for (size_t i = 0; i < missing.size();)
				{
					std::string id = findAction(js, missing[i]->name);
					if (id.empty()) { i++; continue; }
					missing[i]->id = id;
					found |= missing[i] == &want;
					missing.erase(missing.begin() + i);
				}
			}
			printf("site: looked up %s: %s\n", want.name, found ? "found" : "missing");
			if (!found) return false;
			Json j = Json::object();
			for (auto& x : actions) j.set(x.name, x.id);
			std::ofstream(file) << j.dump(1);
			return true;
		}

		void load()
		{
			std::ifstream f(file);
			std::stringstream t;
			t << f.rdbuf();
			Json j;
			if (!Json::parse(t.str(), j)) return;
			for (auto& x : actions) if (!j[x.name].str().empty()) x.id = j[x.name].str();
		}

		static bool read(const Job& j, const std::string& body, SiteAnswer& a)
		{
			switch (j.type)
			{
			case SiteAnswer::Sets: case SiteAnswer::Picked: return readSets(body, a.page);
			case SiteAnswer::LiveNow: return readLive(body, a.live);
			default: return readNames(body, a.names);
			}
		}

		void answer(const Job& j, SiteAnswer& a)
		{
			a.type = j.type;
			a.tag = j.tag;
			for (int attempt = 0; attempt < 2; attempt++)
			{
				bool tls = false;
				std::string body;
				tlsTrouble = &tls;
				int r = fetch(Host + actions[j.action].page, actions[j.action].id, j.body, body);
				tlsTrouble = nullptr;
				bool ok = r >= 0 && read(j, body, a);
				if (ok) { a.err = Err::None; return; }
				a.err = tls ? Err::Tls : r >= 0 ? Err::Unsupported : r == AVERROR_EXIT ? Err::Timeout : netError(r);
				bool refused = r >= 0 || a.err == Err::NotFound || a.err == Err::Denied || a.err == Err::Unsupported;
				a.page = SetPage();
				a.names = NamePage();
				a.live = Live();
				if (stop || !refused || attempt || !lookUp(j.action)) return;
			}
		}

		// The site marks only sets as staff picks, so the shows that have some are found by reading all picks: five pages in
		// December 2026. True: j now asks for the next page, and other questions can go first
		bool countPicked(Job& j, SiteAnswer& a)
		{
			if (j.body.empty())
			{
				picked.clear();
				picksPages = 0;
				a.type = j.type;
				a.tag = j.tag;
				std::ifstream f(picksFile);
				std::stringstream t;
				t << f.rdbuf();
				if (readPicks(t.str(), time(nullptr), a.names.names)) return false;
				j.body = setsRequest("", true, PicksPage, Kind::All, "", true);
			}
			answer(j, a);
			if (a.err != Err::None) return false;
			countPicks(picked, a.page.sets);
			if (!a.page.next.empty() && ++picksPages < MostPicksPages)
			{
				j.body = setsRequest(a.page.next, true, PicksPage, Kind::All, "", true);
				return true;
			}
			a.page = SetPage();
			a.names.names = picked;
			std::ofstream(picksFile) << picksText(picked, time(nullptr));
			return false;
		}

		static std::string whole(const std::string& path)
		{
			std::ifstream f(path);
			std::stringstream t;
			t << f.rdbuf();
			return t.str();
		}

		void known(std::shared_ptr<const Index> i)
		{
			index = i;
			SiteAnswer a;
			a.type = SiteAnswer::AllNames;
			a.index = i;
			std::lock_guard<std::mutex> l(m);
			answers.push_back(std::move(a));
		}

		// One page at a time, as with the staff picks. True: j asks for the next one
		bool countAll(Job& j, SiteAnswer& a)
		{
			double now = (double)time(nullptr);
			if (j.body.empty())
			{
				if (!index)
				{
					auto own = std::make_shared<Index>(), old = std::make_shared<Index>();
					bool mine = own->parse(whole(indexFile)), theirs = old->parse(whole(brought));
					if (mine || theirs) known(mine && (!theirs || own->read >= old->read) ? own : old);
				}
				// A clock that is behind the index is wrong: nothing can be said about its age then
				if (counting || (index && (now - index->read < Counting::Fresh || (indexAt && av_gettime_relative() - indexAt < 600 * 1000000LL)))) return false;
				indexAt = av_gettime_relative();
				counting = std::make_unique<Counting>(index ? *index : Index(), now);
				step = indexPages = namesSkip = 0;
				j.body = setsRequest("", true, IndexPage);
			}
			answer(j, a);
			if (a.err != Err::None)
			{
				printf("site: index: %s\n", errText(a.err));
				counting.reset();
				if (!index) { std::lock_guard<std::mutex> l(m); SiteAnswer none; none.type = SiteAnswer::AllNames; none.err = a.err; answers.push_back(none); }
				return false;
			}
			auto ask = [&](int to)
			{
				step = to;
				j.type = SiteAnswer::Names;
				j.action = to == 1 ? Shows : Artists;
				j.body = to == 3 ? namesRequest(MostNames, 0, true) : namesRequest(NamesPage, namesSkip, false);
				return true;
			};
			if (step == 0)
			{
				if (counting->add(a.page) && ++indexPages < MostIndexPages) { j.body = setsRequest(a.page.next, true, IndexPage); return true; }
				if (counting->anew()) return ask(1);		// what the site says about them
			}
			else
			{
				counting->notes(step == 1 ? Kind::Show : Kind::Artist, a.names.names);
				namesSkip += NamesPage;
				if (step < 3 && !a.names.names.empty() && namesSkip < std::min(a.names.total, MostNames)) return ask(step);
				namesSkip = 0;
				if (step < 3) return ask(step + 1);
			}
			auto n = std::make_shared<Index>(counting->done(now));
			printf("site: index: %d %ssets, %d shows, %d artists\n", counting->added(), counting->anew() ? "" : "new ", (int)n->names[0].size(), (int)n->names[1].size());
			counting.reset();
			std::string tmp = indexFile + ".new";
			{ std::ofstream f(tmp); f << n->text(); f.close(); if (f) rename(tmp.c_str(), indexFile.c_str()); }
			known(n);
			return false;
		}

		static void run(std::shared_ptr<Shared> s)
		{
			s->load();
			std::unique_lock<std::mutex> l(s->m);
			for (;;)
			{
				s->cv.wait(l, [&] { return s->stop || !s->jobs.empty(); });
				if (s->stop) return;
				Job j = s->jobs.front();
				s->jobs.pop_front();
				l.unlock();
				SiteAnswer a;
				bool more = false, quiet = j.index;
				if (j.index) more = s->countAll(j, a);
				else if (j.type == SiteAnswer::Picked) more = s->countPicked(j, a);
				else s->answer(j, a);
				l.lock();
				if (more) s->jobs.push_back(std::move(j));
				else if (!quiet) s->answers.push_back(std::move(a));
			}
		}

		void add(Job j)
		{
			{
				std::lock_guard<std::mutex> l(m);
				// While words are being typed only the last search counts
				if (j.action >= FindEpisodes) jobs.erase(std::remove_if(jobs.begin(), jobs.end(), [&](const Job& o) { return o.action == j.action; }), jobs.end());
				jobs.push_back(std::move(j));
			}
			cv.notify_all();
		}
	};

	Site::Site(std::string ca, std::string folder, std::string brought) : s(std::make_shared<Shared>())
	{
		s->ca = std::move(ca);
		s->file = folder + "/site.json";
		s->picksFile = folder + "/picks.json";
		s->indexFile = folder + "/index.json";
		s->brought = std::move(brought);
		avformat_network_init();
		std::thread(Shared::run, s).detach();
	}

	Site::~Site() { close(); }

	void Site::askSets(int tag, const std::string& cursor, bool newest, Kind kind, const std::string& key, bool picks) { s->add({SiteAnswer::Sets, tag, kind, kind == Kind::Search ? FindEpisodes : Episodes, setsRequest(cursor, newest, PageSize, kind, key, picks)}); }
	void Site::askLive() { s->add({SiteAnswer::LiveNow, 0, Kind::All, LiveStreams, "[]"}); }
	void Site::askIndex() { s->add({SiteAnswer::Sets, 0, Kind::All, Episodes, "", true}); }
	void Site::askPicked(int tag) { s->add({SiteAnswer::Picked, tag, Kind::Show, Episodes, ""}); }
	void Site::askSearch(int tag, Kind kind, const std::string& words) { s->add({SiteAnswer::Names, tag, kind, kind == Kind::Show ? FindShows : FindArtists, searchRequest(words, MostFound, 0)}); }

	bool Site::poll(SiteAnswer& a)
	{
		std::lock_guard<std::mutex> l(s->m);
		if (s->answers.empty()) return false;
		a = std::move(s->answers.front());
		s->answers.pop_front();
		return true;
	}

	void Site::close()
	{
		{ std::lock_guard<std::mutex> l(s->m); s->stop = true; }
		s->cv.notify_all();
	}
}
