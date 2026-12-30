#include "core/visuals.h"
#include "core/text.h"
#include <algorithm>
#include <cstring>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <zlib.h>

namespace ba
{
	namespace
	{
		bool inflateRaw(const std::string& in, std::string& out)
		{
			z_stream z{};
			if (inflateInit2(&z, -15) != Z_OK) return false;
			z.next_in = (Bytef*)in.data(); z.avail_in = (uInt)in.size();
			z.next_out = (Bytef*)out.data(); z.avail_out = (uInt)out.size();
			int r = inflate(&z, Z_FINISH);
			bool ok = r == Z_STREAM_END && z.total_out == out.size();
			inflateEnd(&z);
			return ok;
		}
		std::string readAll(const std::string& file)
		{
			std::ifstream f(file, std::ios::binary);
			std::stringstream s;
			if (f) s << f.rdbuf();
			return s.str();
		}
		std::vector<std::string> split(const std::string& s, char c)
		{
			std::vector<std::string> a(1);
			for (char x : s) if (x == c) a.emplace_back(); else a.back() += x;
			return a;
		}
		uint32_t le(const char* p) { auto u = (const unsigned char*)p; return u[0] | u[1] << 8 | u[2] << 16 | (uint32_t)u[3] << 24; }
		bool in(const std::vector<int>& a, int i) { return std::find(a.begin(), a.end(), i) != a.end(); }
		std::string thousands(int n) { std::string s = std::to_string(n); for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert(i, ","); return s; }

		std::vector<Shelf> tens(int n, int by, const char* word, int first)		// "Effects 0-9"
		{
			std::vector<Shelf> a;
			for (int i = 0; i < n; i++)
			{
				if (i % by == 0) a.push_back({std::string(word) + " " + std::to_string(i + first) + "-" + std::to_string(std::min(i + by, n) - 1 + first), {}, {}, false});
				a.back().members.push_back(i);
			}
			return a;
		}
		std::vector<Shelf> banks(int n, int by)
		{
			std::vector<Shelf> a;
			for (int i = 0; i < n; i++)
			{
				if (i % by == 0) a.push_back({"Bank " + std::to_string(i / by + 1), {}, {}, true});
				a.back().members.push_back(i);
			}
			return a;
		}
		std::vector<Shelf> shelvesOf(Engine e, const std::vector<std::string>& names)
		{
			const int n = (int)names.size();
			std::vector<Shelf> a;
			if (e == Engine::Vlm) return banks(n, 9);
			if (e == Engine::Colourspace) return banks(n, 16);
			if (e == Engine::Vlm2) return tens(n, 10, "Effects", 0);
			if (e == Engine::Neon) return tens(n, 10, "Presets", 1);
			if (e == Engine::TripATron)
			{
				static const char* const kinds[][2] = {{"Mandala", "Mandalas"}, {"Laser", "Lasers"}, {"Ribbons", "Ribbons"}, {"Fan", "Fans"}, {"", "Demo lasers"}};
				for (auto& k : kinds) a.push_back({k[1], {}, {}, false});
				for (int i = 0; i < n; i++) for (size_t k = 0; k < 5; k++) if (startsWith(names[i], kinds[k][0])) { a[k].members.push_back(i); break; }
				a.erase(std::remove_if(a.begin(), a.end(), [](const Shelf& s) { return s.members.empty(); }), a.end());
				return a;
			}
			Shelf all{info(e).title, {}, {}, false};
			for (int i = 0; i < n; i++) all.members.push_back(i);
			if (n) a.push_back(all);
			return a;
		}
	}

	bool Pack::open(const std::string& path)
	{
		std::ifstream f(path, std::ios::binary);
		char head[16];
		items.clear();
		if (!f.read(head, 16) || memcmp(head, "LOTPACK1", 8)) return false;
		const uint32_t packed = le(head + 8), plain = le(head + 12);
		if (packed > (8u << 20) || plain > (32u << 20)) return false;
		std::string z(packed, 0), t(plain, 0);
		if (!f.read(&z[0], packed) || !inflateRaw(z, t)) return false;
		file = path;
		base = 16 + packed;
		std::istringstream lines(t);
		for (std::string l; std::getline(lines, l);)
		{
			auto c = split(l, '\t');
			if (c.size() == 4) items.push_back({c[0], (uint32_t)strtoul(c[1].c_str(), nullptr, 10), (uint32_t)strtoul(c[2].c_str(), nullptr, 10), (uint32_t)strtoul(c[3].c_str(), nullptr, 10)});
		}
		return !items.empty();
	}
	std::vector<std::string> Pack::names() const { std::vector<std::string> a; for (auto& i : items) a.push_back(i.name); return a; }
	std::string Pack::text(int i) const
	{
		if (i < 0 || i >= (int)items.size() || items[i].size > (8u << 20) || items[i].packed > (8u << 20)) return "";
		std::ifstream f(file, std::ios::binary);
		std::string z(items[i].packed, 0), t(items[i].size, 0);
		return f.seekg((std::streamoff)base + items[i].at) && f.read(&z[0], (std::streamsize)z.size()) && inflateRaw(z, t) ? t : "";
	}

	// The names, and in which folder each of them is

	void Catalogue::load(const std::string& share, const std::string& own)
	{
		if (pack.open(share + "/visuals.pack")) setMilk(pack.names(), readAll(share + "/milkdrop-folders.txt"));
		for (int i = 1; i < Engines; i++) learn((Engine)i, readAll((info((Engine)i).file ? own : share) + "/" + info((Engine)i).id + ".txt"));
	}

	void Catalogue::learn(Engine e, const std::string& list)
	{
		Part p;
		std::istringstream lines(list);
		for (std::string l; std::getline(lines, l);)
		{
			auto c = split(l, '\t');
			if (c.size() != 3) continue;
			p.names.push_back(c[0]); p.comes.push_back(c[1] == "1"); p.hard.push_back(c[2] == "1");
		}
		p.shelves = shelvesOf(e, p.names);
		part[(int)e] = std::move(p);
	}

	void Catalogue::setMilk(std::vector<std::string> names, const std::string& folders)
	{
		Part& p = part[0];
		p = Part();
		p.names = std::move(names);
		p.comes.assign(p.names.size(), 1);
		p.hard.assign(p.names.size(), 0);		// nobody has measured them
		std::unordered_map<std::string, int> where;
		for (int i = (int)p.names.size() - 1; i >= 0; i--) where[p.names[i]] = i;
		std::vector<char> placed(p.names.size());
		std::istringstream lines(folders);
		Shelf *top = nullptr, *sub = nullptr;
		for (std::string l; std::getline(lines, l);)
		{
			if (l.empty()) continue;
			if (l[0] == '/')
			{
				auto c = split(l.substr(1), '/');
				top = nullptr;
				for (Shelf& s : p.shelves) if (s.title == c[0]) top = &s;
				if (!top) { p.shelves.push_back({c[0], {}, {}, false}); top = &p.shelves.back(); }
				if (c.size() > 1) { top->inner.push_back({c[1], {}, {}, false}); sub = &top->inner.back(); } else sub = nullptr;
				continue;
			}
			int i = -1;
			if (auto t = l.find('\t'); t != std::string::npos) i = atoi(l.c_str() + t + 1);		// a name that is there twice
			else if (auto w = where.find(l); w != where.end()) i = w->second;
			if (!top || i < 0 || i >= (int)placed.size() || placed[i]) continue;
			placed[i] = 1;
			top->members.push_back(i);
			if (sub) sub->members.push_back(i);
		}
		Shelf rest{"Others", {}, {}, false};
		for (int i = 0; i < (int)placed.size(); i++) if (!placed[i]) rest.members.push_back(i);
		if (!rest.members.empty()) p.shelves.push_back(rest);
	}

	std::vector<Engine> Catalogue::engines() const { std::vector<Engine> a; for (int i = 0; i < Engines; i++) if (has((Engine)i)) a.push_back((Engine)i); return a; }
	const std::string& Catalogue::name(const Pick& p) const { static const std::string none; return valid(p) ? part[(int)p.engine].names[p.number] : none; }
	bool Catalogue::hard(const Pick& p) const { return valid(p) && part[(int)p.engine].hard[p.number]; }
	bool Catalogue::comes(const Pick& p) const
	{
		if (!valid(p) || !part[(int)p.engine].comes[p.number] || (limit && hard(p))) return false;
		auto s = slow.find(p);
		return s == slow.end() || s->second < 3;
	}
	std::vector<Pick> Catalogue::open(const std::vector<Pick>& a) const { std::vector<Pick> r; for (auto& p : a) if (comes(p)) r.push_back(p); return r; }

	std::vector<Pick> Catalogue::find(const std::string& text) const
	{
		const std::string q = lower(trim(text));
		std::vector<Pick> first, then;
		if (q.size() < 2) return first;
		std::vector<std::string> words;
		for (auto& w : split(q, ' ')) if (!w.empty()) words.push_back(w);
		auto look = [&](Engine e, const Shelf& s, const std::string& above) {
			for (int i : s.members)
			{
				const std::string n = lower(part[(int)e].names[i]), all = n + above;
				if (!comes({e, i}) || !std::all_of(words.begin(), words.end(), [&](const std::string& w) { return all.find(w) != std::string::npos; })) continue;
				(n.rfind(q, 0) == 0 ? first : then).push_back({e, i});
			}
		};
		for (Engine e : engines())
			for (const Shelf& s : shelves(e))
			{
				const std::string above = " " + lower(s.title) + " " + lower(info(e).title);
				if (s.inner.empty()) look(e, s, above);
				else for (const Shelf& i : s.inner) look(e, i, " " + lower(i.title) + above);
			}
		first.insert(first.end(), then.begin(), then.end());
		return first;
	}

	std::string Catalogue::placeOf(const Pick& p) const
	{
		std::string t = info(p.engine).title;
		if (!valid(p) || shelves(p.engine).size() < 2) return t;
		for (const Shelf& s : shelves(p.engine)) if (in(s.members, p.number))
		{
			t += ", " + s.title;
			for (const Shelf& i : s.inner) if (in(i.members, p.number)) return t + ", " + i.title;
			break;
		}
		return t;
	}

	std::optional<Pick> Catalogue::named(Engine e, int number, const std::string& n) const
	{
		if (e == Engine::All) return {};
		if (valid({e, number}) && name({e, number}) == n) return Pick{e, number};
		const auto& a = part[(int)e].names;
		auto i = std::find(a.begin(), a.end(), n);
		if (i == a.end()) return {};
		return Pick{e, int(i - a.begin())};
	}

	// What comes next

	static Json entry(const Catalogue& c, const Pick& p) { Json j = Json::object(); j.set("engine", info(p.engine).id).set("number", p.number).set("name", c.name(p)); return j; }
	static std::optional<Pick> entry(const Catalogue& c, const Json& j) { return c.named(engineOf(j["engine"].str()), j["number"].num(-1), j["name"].str()); }
	static const char* const kinds[] = {"everything", "only", "favorites", "list"};

	void Plan::load(const Json& j)
	{
		cat.limit = j["limit"].boolean(true);
		cat.slow.clear();
		for (auto& s : j["slow"].a) if (auto p = entry(cat, s)) cat.slow[*p] = std::clamp(s["level"].num(1), 1, 3);
		chosen = j["engine"].type == Json::String ? engineOf(j["engine"].str()) : Engine::MilkDrop;
		if (!cat.has(chosen)) chosen = Engine::MilkDrop;
		favs.clear();
		for (auto& f : j["favorites"].a) if (auto p = entry(cat, f); p && !starred(*p)) favs.push_back(*p);
		for (auto& d : j["decks"].a) if (Engine e = engineOf(d["engine"].str()); e != Engine::All) { decks[(int)e] = Deck(); decks[(int)e].seed = (unsigned)d["seed"].num(0); decks[(int)e].at = d["at"].num(-1); }

		const Json& p = j["plays"];
		plays = Source();
		for (int k = 1; k < 4; k++) if (p["kind"].str() == kinds[k])
		{
			std::vector<std::string> path;
			for (auto& s : p["path"].a) path.push_back(s.str());
			const Engine e = engineOf(p["engine"].str());
			if (!p["query"].str().empty()) { plays = found(p["query"].str()); plays.kind = (Source::Kind)k; }
			else plays = e == Engine::All ? favorites((Source::Kind)k) : source((Source::Kind)k, e, path);
			resume = entry(cat, p["at"]);
		}
		if (cat.open(plays.picks).empty()) plays = Source();
		if (auto l = entry(cat, j["lock"]); l && !(cat.limit && cat.hard(*l))) { locked = true; resume = l; }
	}

	void Plan::save(Json& j) const
	{
		j.set("engine", info(chosen).id).set("limit", cat.limit);
		auto here = now() ? now() : resume;
		if (locked && here) j.set("lock", entry(cat, before && before->second >= 0 ? before->first[before->second] : *here));
		if (plays.kind != Source::Everything)
		{
			Json p = Json::object(), path = Json::array();
			for (auto& s : plays.path) path.a.push_back(s);
			p.set("kind", kinds[plays.kind]).set("engine", info(plays.engine).id).set("path", path).set("query", plays.query);
			if (here) p.set("at", entry(cat, *here));
			j.set("plays", p);
		}
		Json f = Json::array(), d = Json::array(), s = Json::array();
		for (auto& p : favs) f.a.push_back(entry(cat, p));
		for (int i = 0; i < Engines; i++) if (decks[i].at >= 0) { Json x = Json::object(); x.set("engine", info((Engine)i).id).set("seed", (int)decks[i].seed).set("at", decks[i].at); d.a.push_back(x); }
		for (auto& [p, level] : cat.slow) { Json x = entry(cat, p); x.set("level", level); s.a.push_back(x); }
		j.set("favorites", f).set("decks", d).set("slow", s);
	}

	bool Plan::starred(const Pick& p) const { return std::find(favs.begin(), favs.end(), p) != favs.end(); }

	void Plan::begin()
	{
		if (at >= 0 || waiting) return;
		auto r = resume;
		resume.reset();
		if (locked)
		{
			if (r && !broken.count(r->engine)) return show(*r);
			locked = false;
		}
		if (plays.kind == Source::List)
		{
			auto line = cat.open(plays.picks);
			if (r && std::find(line.begin(), line.end(), *r) != line.end()) return show(*r);
			if (!line.empty()) return show(line[0]);
		}
		next();
	}

	void Plan::free() { if (locked) { locked = false; changed(); } }

	void Plan::show(const Pick& p, bool jump)
	{
		waiting = Waiting{p, jump};
		changed();
		if (made.count(p.engine)) ready(p.engine);
		else if (broken.count(p.engine)) lost(p.engine);
	}

	void Plan::ready(Engine e)
	{
		made.insert(e);
		if (!waiting || waiting->pick.engine != e) return;
		auto w = *waiting;
		waiting.reset();
		add(w.pick, w.jumped);
	}

	void Plan::add(const Pick& p, bool jump)
	{
		past.resize(at + 1);
		past.push_back(p);
		if (past.size() > 200) past.erase(past.begin());
		at = (int)past.size() - 1;
		way = 0;
		jumped = jump;
		last[p.engine] = p.number;
		turn++;
		changed();
	}

	int Plan::draw(Engine e)
	{
		Deck& d = decks[(int)e];
		const int n = cat.count(e);
		for (int tries = 0; tries < 2 * n + 2; tries++)
		{
			if (d.at < 0 || d.at >= n) { d.seed = chance() & 0xFFFFFF; d.at = 0; d.order.clear(); }
			if ((int)d.order.size() != n)		// the same order again after a restart
			{
				d.order.resize(n);
				for (int i = 0; i < n; i++) d.order[i] = i;
				std::mt19937 r(d.seed);
				for (int i = n - 1; i > 0; i--) std::swap(d.order[i], d.order[r() % (i + 1)]);
			}
			int i = d.order[d.at++];
			if (cat.comes({e, i})) return i;
		}
		return 0;
	}

	Engine Plan::lot()		// which engine is next
	{
		auto runs = [&](Engine e) { return cat.has(e) && !broken.count(e); };
		if (chosen != Engine::All && runs(chosen)) return chosen;
		std::vector<Engine> a;
		for (Engine e : cat.engines()) if (runs(e)) a.push_back(e);
		if (a.empty()) return Engine::MilkDrop;
		if (chosen != Engine::All) return a[0];
		const size_t n = past.size();
		if (n > 1 && past[n - 1].engine == past[n - 2].engine && a.size() > 1) a.erase(std::remove(a.begin(), a.end(), past[n - 1].engine), a.end());	// never the same one three times
		return a[luck(a.size())];
	}

	void Plan::next()
	{
		if (plays.kind != Source::Everything)
		{
			std::vector<Pick> pool;
			for (auto& p : cat.open(plays.picks)) if (!broken.count(p.engine)) pool.push_back(p);
			if (!pool.empty())
			{
				std::set<Pick> late;		// not one of the last ones
				for (size_t i = 0; i < std::min({(size_t)60, pool.size() / 2, past.size()}); i++) late.insert(past[past.size() - 1 - i]);
				if (at >= 0) late.insert(past[at]);
				std::vector<Pick> fresh;
				for (auto& p : pool) if (!late.count(p)) fresh.push_back(p);
				return show(fresh.empty() ? pool[0] : fresh[luck(fresh.size())]);
			}
			plays = Source();		// nothing left to play there
		}
		Engine e = lot();
		if (broken.count(e)) { waiting.reset(); changed(); return; }		// nothing runs here
		show({e, draw(e)});
	}

	void Plan::step(int by)
	{
		free();
		if (plays.kind != Source::List) return wander(by);
		auto line = cat.open(plays.picks);
		if (at < 0 && !waiting) return begin();
		if (line.empty()) return;
		const int n = (int)line.size();
		auto i = std::find(line.begin(), line.end(), waiting ? waiting->pick : past[at]);
		int k = i == line.end() ? (by > 0 ? -1 : 0) : int(i - line.begin());
		show(line[((k + by) % n + n) % n]);
	}

	void Plan::wander(int by)
	{
		if (at < 0) { if (by > 0) next(); return; }
		if (waiting) { if (by > 0) next(); else { waiting.reset(); changed(); } return; }		// another one instead, or none
		if (at + by < 0) return;
		if (at + by >= (int)past.size()) return next();
		at += by;
		way = by;
		jumped = false;
		last[past[at].engine] = past[at].number;
		turn++;
		changed();
	}

	void Plan::onward()		// a jump led to one that stays black: the next one of its group
	{
		const Pick p = past[at];
		std::vector<int> line;
		for (auto& s : cat.shelves(p.engine)) line.insert(line.end(), s.members.begin(), s.members.end());
		const int n = (int)line.size(), k = int(std::find(line.begin(), line.end(), p.number) - line.begin());
		for (int i = 1; i < n; i++) if (cat.comes({p.engine, line[(k + i) % n]})) return add({p.engine, line[(k + i) % n]}, true);
		next();
	}

	std::optional<Plan::Rack> Plan::rack() const
	{
		if (waiting || at < 0) return {};
		const Pick p = past[at];
		if (plays.kind == Source::Everything ? chosen == Engine::All : plays.engine == Engine::All || !plays.query.empty()) return {};
		const std::vector<Shelf>* all = &cat.shelves(p.engine);
		if (plays.path.size() > 1) for (auto& s : *all) if (s.title == plays.path[0]) { all = &s.inner; break; }
		Rack r{{}, 0};
		for (auto& s : *all) if (std::any_of(s.members.begin(), s.members.end(), [&](int i) { return cat.comes({p.engine, i}); })) r.open.push_back(&s);
		if (r.open.size() < 2) return {};
		for (size_t i = 0; i < r.open.size(); i++) if (plays.path.empty() ? in(r.open[i]->members, p.number) : r.open[i]->title == plays.path.back()) { r.now = (int)i; break; }
		return r;
	}

	std::optional<Plan::Place> Plan::place() const
	{
		auto r = rack();
		if (!r) return {};
		const Shelf& s = *r->open[r->now];
		const std::string of = " of " + std::to_string(r->open.size());
		return Place{(plays.kind == Source::Only ? "Only " : "") + (s.numbered ? s.title + of : s.title + ", " + std::to_string(r->now + 1) + of), r->now, (int)r->open.size()};
	}

	std::string Plan::words() const
	{
		switch (plays.kind)
		{
		case Source::Only: return "Only " + plays.title;
		case Source::Favorites: return "Favorites";
		case Source::List:
		{
			auto line = cat.open(plays.picks);
			auto i = at >= 0 ? std::find(line.begin(), line.end(), past[at]) : line.end();
			return i == line.end() ? plays.title : thousands(int(i - line.begin()) + 1) + " of " + thousands((int)line.size()) + ", " + plays.title;
		}
		default: return "";
		}
	}

	bool Plan::jump(int by)
	{
		auto r = rack();
		if (!r) return false;
		const int n = (int)r->open.size();
		const Shelf& s = *r->open[((r->now + by) % n + n) % n];
		const Engine e = past[at].engine;
		for (int i : s.members) if (cat.comes({e, i}))
		{
			free();
			if (!plays.path.empty()) { auto path = plays.path; path.back() = s.title; plays = source(plays.kind, plays.engine, path); }
			add({e, i}, true);
			return true;
		}
		return false;
	}

	void Plan::flip(int by)
	{
		std::vector<Engine> a = cat.engines();
		a.push_back(Engine::All);
		int n = (int)a.size(), i = int(std::find(a.begin(), a.end(), chosen) - a.begin());
		choose(a[((i + by) % n + n) % n]);
	}

	void Plan::choose(Engine e)
	{
		if (!cat.has(e)) return;
		if (e == chosen) { if (plays.kind != Source::Everything) play(Source()); return; }
		chosen = e;
		plays = Source();
		waiting.reset();
		changed();
		free();
		if (at < 0) { resume.reset(); return; }		// begin() starts it
		if (e == Engine::All || e == past[at].engine) return;
		auto l = last.find(e);
		if (l != last.end() && cat.comes({e, l->second})) show({e, l->second}); else next();
	}

	void Plan::lock(bool on)
	{
		if (!on) return free();
		if (at < 0 || locked) return;
		waiting.reset();		// the one that can be seen
		locked = true;
		changed();
	}

	void Plan::favorite()
	{
		if (at < 0) return;
		const Pick p = past[at];
		auto i = std::find(favs.begin(), favs.end(), p);
		if (i != favs.end()) favs.erase(i); else favs.push_back(p);
		if (plays.engine == Engine::All && plays.query.empty() && plays.kind != Source::Everything) { if (favs.empty()) plays = Source(); else plays = favorites(plays.kind); }
		changed();
	}

	void Plan::setLimit(bool on)
	{
		cat.limit = on;
		changed();
		if (!on || at < 0) return;
		const Pick here = past[at];
		past.resize(at + 1);
		past.erase(std::remove_if(past.begin(), past.end(), [&](const Pick& p) { return cat.hard(p); }), past.end());		// also those that were shown before
		at = (int)past.size() - 1;
		if (waiting && cat.hard(waiting->pick)) waiting.reset();
		if (cat.hard(here)) { free(); next(); }
	}

	Source Plan::source(Source::Kind k, Engine e, const std::vector<std::string>& path) const
	{
		Source s;
		s.kind = k; s.engine = e; s.path = path;
		s.title = path.empty() ? info(e).title : path.back();
		const std::vector<Shelf>* all = &cat.shelves(e);
		std::vector<const Shelf*> of;
		for (auto& x : *all) of.push_back(&x);
		for (auto& t : path)
		{
			const Shelf* hit = nullptr;
			for (auto* x : of) if (x->title == t) hit = x;
			if (!hit) return s;
			of = {hit};
			if (&t != &path.back()) { of.clear(); for (auto& x : hit->inner) of.push_back(&x); }
		}
		for (auto* x : of) for (int i : x->members) s.picks.push_back({e, i});
		return s;
	}
	Source Plan::favorites(Source::Kind k) const { Source s; s.kind = k; s.title = "Favorites"; s.picks = favs; return s; }
	Source Plan::found(const std::string& words) const { Source s; s.kind = Source::List; s.query = words; s.title = "\"" + words + "\""; s.picks = cat.find(words); return s; }

	void Plan::play(const Source& s, std::optional<Pick> first)
	{
		if (before) { past = before->first; at = before->second; before.reset(); if (!first) turn++; }		// what was only looked at is not part of the way back
		browsing = false;
		waiting.reset();
		free();
		plays = s;
		const Engine e = s.kind == Source::List && first ? first->engine : s.engine;
		if (s.kind != Source::Everything && e != Engine::All) chosen = e;
		changed();
		if (first) return show(*first);
		if (at < 0) return begin();
		const bool part = s.kind == Source::Everything ? chosen == Engine::All || chosen == past[at].engine : std::find(s.picks.begin(), s.picks.end(), past[at]) != s.picks.end();
		if (!part) next();
	}

	void Plan::browse() { if (browsing) return; before.emplace(past, at); browsing = true; waiting.reset(); changed(); }
	void Plan::look(const Pick& p) { if (browsing && cat.valid(p) && !(waiting ? waiting->pick == p : at >= 0 && past[at] == p)) show(p); }
	void Plan::leave()
	{
		if (!browsing) return;
		auto was = now();
		waiting.reset();
		browsing = false;
		past = before->first; at = before->second;
		before.reset();
		if (now() != was) turn++;
		changed();
	}

	void Plan::over() { if (!stays() && !waiting && at >= 0) next(); }
	void Plan::leaves()
	{
		if (stays() || waiting || at < 0) return;
		if (jumped) onward();
		else if (way < 0 && at > 0) wander(-1);		// back stays back
		else next();
	}

	void Plan::lost(Engine e)
	{
		made.erase(e);
		broken.insert(e);
		last.erase(e);
		changed();
		const bool wanted = waiting && waiting->pick.engine == e, seen = at >= 0 && past[at].engine == e;
		if (wanted) waiting.reset();
		if (seen) free();
		past.erase(std::remove_if(past.begin(), past.end(), [&](const Pick& p) { return p.engine == e; }), past.end());
		at = (int)past.size() - 1;
		if (before) { auto& b = before->first; b.erase(std::remove_if(b.begin(), b.end(), [&](const Pick& p) { return p.engine == e; }), b.end()); before->second = (int)b.size() - 1; }
		if ((wanted && !browsing) || seen) next();
	}
}
