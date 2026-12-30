#include "library.h"
#include "json.h"
#include "text.h"
#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <fcntl.h>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <thread>
#include <unistd.h>

namespace ba
{
	namespace
	{
		bool readFile(const std::string& path, Json& j)
		{
			std::ifstream f(path);
			std::string text((std::istreambuf_iterator<char>(f)), {});
			return Json::parse(text, j);
		}

		// A full card or a loss of power leaves the old file as it was: the new one is on the card before it takes the name
		void writeFile(const std::string& path, const std::string& text)
		{
			std::string tmp = path + ".new";
			FILE* f = fopen(tmp.c_str(), "w");
			if (!f) return;
			bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
			ok &= fflush(f) == 0 && fsync(fileno(f)) == 0;
			ok &= fclose(f) == 0;
			if (!ok || rename(tmp.c_str(), path.c_str())) { remove(tmp.c_str()); return; }
			int d = open(path.substr(0, path.rfind('/') + 1).c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);	// and the name too
			if (d >= 0) { fsync(d); close(d); }
		}

		// FAT can lose the name when the power goes during the rename. The new file is complete then
		bool readKept(const std::string& path, Json& j)
		{
			if (readFile(path, j) && j.type == Json::Object) return true;
			rename(path.c_str(), (path + ".bad").c_str());		// what can't be read is kept, not overwritten
			return readFile(path + ".new", j) && j.type == Json::Object && !rename((path + ".new").c_str(), path.c_str());
		}

		int64_t whole(const Json& j) { return j.type == Json::Number && j.n > 0 && j.n < 1e12 ? (int64_t)j.n : 0; }
		Json number(double n) { Json j(0); j.n = n; return j; }

		Json fromSet(const Set& s)
		{
			Json tracks = Json::array();
			for (auto& t : s.tracks) tracks.a.push_back(std::move(Json::object().set("at", number(t.at)).set("title", t.title).set("artist", t.artist)));
			Json j = Json::object(), who = Json::array();
			for (auto& k : s.artistKeys) who.a.push_back(k);
			j.set("id", s.id).set("title", s.title).set("url", s.url).set("when", s.when).set("artists", s.artists).set("genres", s.genres).set("location", s.location);
			j.set("show", s.show).set("showKey", s.showKey).set("length", number(s.length)).set("tracks", tracks).set("artistKeys", who);
			return j;
		}

		bool toSet(const Json& j, Set& s)
		{
			s.id = j["id"].str();
			s.title = j["title"].str();
			s.url = j["url"].str();
			if (!startsWith(s.url, "https://")) s.url.clear();
			s.when = j["when"].str();
			s.artists = j["artists"].str();
			s.genres = j["genres"].str();
			s.location = j["location"].str();
			s.show = j["show"].str();
			s.showKey = j["showKey"].str();
			s.length = (double)whole(j["length"]);
			for (auto& k : j["artistKeys"].a) if (!k.str().empty()) s.artistKeys.push_back(k.str());
			for (auto& t : j["tracks"].a) s.tracks.push_back({(double)whole(t["at"]), t["title"].str(), t["artist"].str()});
			return !s.id.empty() && !s.title.empty();
		}

		bool before(const Favorite<Name>& a, const Favorite<Name>& b)
		{
			int x = letterOf(a.item.name), y = letterOf(b.item.name);
			return x != y ? x < y : lower(a.item.name) < lower(b.item.name);
		}
	}

	// A card can take long to confirm, so this has its own thread. Only the newest text of a file is written
	struct Library::Writer
	{
		std::mutex m;
		std::condition_variable cv, idle;
		std::map<std::string, std::string> todo;
		bool busy = false, stop = false;
		std::thread t{[this] { run(); }};

		~Writer()		// writes what is left
		{
			{ std::lock_guard<std::mutex> l(m); stop = true; }
			cv.notify_all();
			t.join();
		}
		void put(const std::string& path, const Json& j)
		{
			std::string text = j.dump() + "\n";
			{ std::lock_guard<std::mutex> l(m); todo[path] = std::move(text); }
			cv.notify_all();
		}
		void wait()
		{
			std::unique_lock<std::mutex> l(m);
			idle.wait(l, [&] { return todo.empty() && !busy; });
		}
		void run()
		{
			std::unique_lock<std::mutex> l(m);
			for (;;)
			{
				cv.wait(l, [&] { return stop || !todo.empty(); });
				if (todo.empty()) return;
				auto next = todo.extract(todo.begin());
				busy = true;
				l.unlock();
				writeFile(next.key(), next.mapped());
				l.lock();
				busy = false;
				if (todo.empty()) idle.notify_all();
			}
		}
	};

	Library::Library(const std::string& folder) : file(folder + "/library.json"), place(folder + "/place.json")
	{
		load();
		writer = std::make_unique<Writer>();
	}
	Library::~Library() = default;
	void Library::flush() const { writer->wait(); }

	void Library::load()
	{
		Json j;
		if (!readKept(file, j)) return;
		for (auto& e : j["recent"].a)
		{
			Heard h;
			if (!toSet(e["set"], h.set) || (int)recent.size() >= Most) continue;
			h.pos = (double)whole(e["pos"]);
			h.done = e["done"].boolean(false);
			h.at = whole(e["at"]);
			h.aside = e["aside"].boolean(false);
			recent.push_back(std::move(h));
		}
		for (auto& e : j["sets"].a) { Favorite<Set> f; if (toSet(e, f.item)) sets.push_back(std::move(f)); }
		for (Kind k : {Kind::Show, Kind::Artist})
		{
			for (auto& e : j[k == Kind::Show ? "shows" : "artists"].a)
			{
				Name n{e["name"].str(), e["key"].str(), e["note"].str(), e["sets"].num(0)};
				if (!n.name.empty() && !n.key.empty()) names(k).push_back({std::move(n), false});
			}
			std::sort(names(k).begin(), names(k).end(), before);
		}
		if (!readFile(place, j)) return;
		for (auto& h : recent) if (h.set.id == j["id"].str() && whole(j["at"]) >= h.at) { h.pos = (double)whole(j["pos"]); h.at = whole(j["at"]); }
	}

	void Library::save() const
	{
		Json r = Json::array(), s = Json::array(), j = Json::object();
		for (auto& h : recent)
		{
			if (h.gone) continue;
			Json o = Json::object();
			o.set("set", fromSet(h.set)).set("pos", number(h.pos)).set("done", h.done).set("at", number((double)h.at));
			if (h.aside) o.set("aside", true);
			r.a.push_back(std::move(o));
		}
		for (auto& f : sets) if (!f.gone) s.a.push_back(fromSet(f.item));
		j.set("recent", r).set("sets", s);
		for (auto* l : {&shows, &artists})
		{
			Json n = Json::array();
			for (auto& f : *l) if (!f.gone) n.a.push_back(std::move(Json::object().set("name", f.item.name).set("key", f.item.key).set("note", f.item.note).set("sets", f.item.sets)));
			j.set(l == &shows ? "shows" : "artists", n);
		}
		writer->put(file, j);
	}

	void Library::savePlace()
	{
		if (recent.empty() || recent[0].gone) return;
		const Heard& h = recent[0];
		writer->put(place, Json::object().set("id", h.set.id).set("pos", number(h.pos)).set("at", number((double)h.at)));
	}

	// ---- what was heard

	const Heard* Library::find(const std::string& id) const
	{
		for (auto& h : recent) if (h.set.id == id) return h.gone ? nullptr : &h;
		return nullptr;
	}

	const Heard* Library::unfinished() const
	{
		for (auto& h : recent) if (!h.gone && !h.done && !h.aside && !h.set.url.empty()) return &h;
		return nullptr;
	}

	double Library::resumeAt(const std::string& id) const
	{
		const Heard* h = find(id);
		return h && !h->done ? std::max(0.0, h->pos - Rewind) : 0;
	}

	bool Library::nearEnd(double pos, double length) { return length > 0 && pos > length - std::min(120.0, length / 10); }

	void Library::heard(const Set& s, double pos, double length, int64_t clock)
	{
		size_t i = 0;
		while (i < recent.size() && recent[i].set.id != s.id) i++;
		bool isNew = i == recent.size(), moved = i > 0, done = nearEnd(pos, length);
		if (isNew) { recent.insert(recent.begin(), Heard()); recent[0].set = s; }
		else if (moved) std::rotate(recent.begin(), recent.begin() + i, recent.begin() + i + 1);
		Heard& h = recent[0];
		bool other = isNew || moved || h.done != done || h.gone || h.aside;
		if (length > 0) h.set.length = length;
		h.pos = pos;
		h.done = done;
		h.gone = h.aside = false;
		h.at = clock;
		if (!other) return;
		if ((int)recent.size() > Most) recent.pop_back();
		revision++;
		save();
	}

	void Library::finished(const std::string& id)
	{
		for (auto& h : recent) if (h.set.id == id && !h.done) { h.done = true; revision++; save(); }
	}

	void Library::setAside()
	{
		for (auto& h : recent) if (!h.done) h.aside = true;
		revision++;
		save();
	}

	void Library::remove(const std::string& id)
	{
		for (auto& h : recent) if (h.set.id == id) h.gone = true;
		revision++;
		save();
	}

	void Library::putBack(const std::string& id)
	{
		for (auto& h : recent) if (h.set.id == id) h.gone = false;
		revision++;
		save();
	}

	void Library::clear()
	{
		recent.clear();
		revision++;
		save();
		::remove(place.c_str());
	}

	// ---- favorites

	bool Library::has(const std::string& id) const { return std::any_of(sets.begin(), sets.end(), [&](auto& f) { return f.item.id == id && !f.gone; }); }

	bool Library::has(Kind kind, const std::string& key) const
	{
		auto& l = const_cast<Library*>(this)->names(kind);
		return std::any_of(l.begin(), l.end(), [&](auto& f) { return f.item.key == key && !f.gone; });
	}

	void Library::toggle(const Set& s)
	{
		auto i = std::find_if(sets.begin(), sets.end(), [&](auto& f) { return f.item.id == s.id; });
		if (i != sets.end()) i->gone = !i->gone;
		else sets.insert(sets.begin(), {s, false});
		revision++;
		save();
	}

	void Library::toggle(Kind kind, const Name& n)
	{
		auto& l = names(kind);
		auto i = std::find_if(l.begin(), l.end(), [&](auto& f) { return f.item.key == n.key; });
		if (i != l.end()) i->gone = !i->gone;
		else { l.push_back({n, false}); std::sort(l.begin(), l.end(), before); }
		revision++;
		save();
	}

	void Library::refresh(Kind kind, const std::vector<Name>& more)
	{
		for (auto& f : names(kind))
			for (auto& n : more)
				if (n.key == f.item.key && ((n.sets && n.sets != f.item.sets) || (!n.note.empty() && n.note != f.item.note)))
				{
					if (n.sets) f.item.sets = n.sets;
					if (!n.note.empty()) f.item.note = n.note;
					revision++;
				}
	}

	void Library::tidy()
	{
		auto drop = [&](auto& l) { size_t n = l.size(); l.erase(std::remove_if(l.begin(), l.end(), [](auto& e) { return e.gone; }), l.end()); if (l.size() != n) revision++; };
		drop(recent); drop(sets); drop(shows); drop(artists);
	}
}
