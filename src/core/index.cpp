#include "index.h"
#include "json.h"
#include "text.h"
#include <algorithm>

namespace ba
{
	static constexpr double Apple = 978307200;		// its dates count from 2001
	static constexpr size_t Seen = 250;

	static std::string order(const std::string& name)
	{
		std::string p = plain(name);
		size_t i = 0;
		while (i < p.size() && !isalnum((unsigned char)p[i])) i++;
		return std::string(1, (char)('A' + letterOf(name))) + p.substr(i == p.size() ? 0 : i);
	}

	void Index::sort()
	{
		for (auto& v : names)
		{
			std::vector<std::pair<std::string, Name>> k;
			for (auto& n : v) k.push_back({order(n.name), std::move(n)});
			std::stable_sort(k.begin(), k.end(), [](auto& a, auto& b) { return a.first < b.first; });
			for (size_t i = 0; i < v.size(); i++) v[i] = std::move(k[i].second);
		}
	}

	bool Index::parse(const std::string& s)
	{
		Json j;
		if (!Json::parse(s, j) || j["names"].type != Json::Array || j["names"].a.empty()) return false;
		*this = Index();
		auto when = [&](const char* k) { return j[k].type == Json::Number ? j[k].n + Apple : 0; };
		full = when("full"); read = when("read"); from = when("from");
		for (auto& i : j["seen"].a) seen.push_back(i.str());
		for (auto& i : j["names"].a)
		{
			Name n;
			n.key = i["key"].str();
			n.name = shown(i["name"].str());
			n.note = shown(i["note"].str());
			n.sets = i["sets"].num(0);
			if (!n.key.empty() && !n.name.empty()) names[i["kind"].str() == "artists"].push_back(std::move(n));
		}
		sort();
		return true;
	}

	std::string Index::text() const
	{
		Json j = Json::object(), s = Json::array(), l = Json::array();
		auto when = [&](const char* k, double t) { Json n(0); n.n = t - Apple; j.set(k, n); };
		when("full", full); when("read", read); when("from", from);
		for (auto& i : seen) s.a.push_back(i);
		for (int w = 0; w < 2; w++)
			for (auto& n : names[w]) l.a.push_back(std::move(Json::object().set("kind", w ? "artists" : "shows").set("name", n.name).set("key", n.key).set("note", n.note).set("sets", n.sets)));
		j.set("seen", s).set("names", l);
		return j.dump();
	}

	const Name* Index::exact(Kind k, const Name& n) const
	{
		const Name* best = nullptr;
		std::string low = lower(n.name);
		for (auto& i : names[k == Kind::Artist])
		{
			if (i.key == n.key) return &i;
			if (lower(i.name) == low && (!best || i.sets > best->sets)) best = &i;
		}
		return best;
	}

	Counting::Counting(const Index& old, double now) : base(old), all(now - old.full > Month || (old.names[0].empty() && old.names[1].empty()))
	{
		if (all) { base = Index(); base.full = now; return; }
		known.insert(old.seen.begin(), old.seen.end());
		for (int w = 0; w < 2; w++) for (auto& n : old.names[w]) found[w].emplace(n.key, n);
	}

	void Counting::one(int w, const std::string& key)
	{
		std::string name = shown(key);
		if (name.empty()) return;
		Name& n = found[w][key];
		n.key = key;
		n.name = name;
		n.sets++;
	}

	bool Counting::add(const SetPage& p)
	{
		for (auto& s : p.sets)
			if (latest.size() < Seen && std::none_of(latest.begin(), latest.end(), [&](auto& l) { return l.first == s.id; })) latest.push_back({s.id, s.start});
		for (auto& s : p.sets)
		{
			if (!all && s.start <= base.from) return false;
			if (!known.insert(s.id).second) continue;		// counted already, also when a new set has moved the pages
			auto a = s.artistKeys;
			std::sort(a.begin(), a.end());
			a.erase(std::unique(a.begin(), a.end()), a.end());
			for (auto& k : a) one(1, k);
			if (!s.showKey.empty()) one(0, s.showKey);
			fresh++;
		}
		return !p.next.empty() && !p.sets.empty();
	}

	void Counting::notes(Kind k, const std::vector<Name>& from)
	{
		auto& f = found[k == Kind::Artist];
		for (auto& n : from) if (auto i = f.find(n.key); i != f.end()) i->second.note = n.note;
	}

	Index Counting::done(double now)
	{
		base.read = now;
		base.seen.clear();
		for (auto& i : latest) base.seen.push_back(i.first);
		base.from = latest.empty() ? 0 : (double)latest.back().second;
		for (int w = 0; w < 2; w++)
		{
			base.names[w].clear();
			for (auto& i : found[w]) base.names[w].push_back(i.second);
		}
		base.sort();
		return base;
	}
}
