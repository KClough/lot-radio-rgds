#include "lot.h"
#include "json.h"
#include "text.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

namespace ba
{
	bool actionResult(const std::string& b, std::string& json, const std::string& row)
	{
		for (size_t i = 0; i < b.size();)
		{
			size_t colon = b.find(':', i);
			if (colon == std::string::npos) return false;
			std::string id = b.substr(i, colon - i);
			i = colon + 1;
			if (i < b.size() && b[i] == 'T')	// long text: T<bytes in hex>,<text> with no line break after it
			{
				size_t comma = b.find(',', i);
				if (comma == std::string::npos || comma - i > 9) return false;
				size_t n = strtoul(b.substr(i + 1, comma - i - 1).c_str(), nullptr, 16);
				if (n > b.size() - comma - 1) return false;
				if (id == row) { json = b.substr(comma + 1, n); return true; }
				i = comma + 1 + n;
				continue;
			}
			size_t e = b.find('\n', i);
			if (e == std::string::npos) e = b.size();
			if (id == row) { json = b.substr(i, e - i); return !json.empty() && json[0] != 'E'; }	// E: the action failed
			i = e + 1;
		}
		return false;
	}

	std::string shown(const std::string& s)
	{
		// The fonts have no colour emoji, and the invisible characters that go with them would show as boxes
		std::string out;
		for (size_t i = 0; i < s.size();)
		{
			uint32_t c = nextCodepoint(s, i);
			if ((c >= 0xFE00 && c <= 0xFE0F) || (c >= 0x200B && c <= 0x200F) || c == 0x2060 || c == 0xFEFF || (c >= 0x1F000 && c <= 0x1FAFF) || c >= 0xE0000) continue;
			if (c < 0x20 || c == 0xA0) c = ' ';
			if (c == ' ' && (out.empty() || out.back() == ' ')) continue;
			out += utf8(c);
		}
		return trim(out);
	}

	static std::string text(const Json& j)
	{
		std::string s = j.str();
		if (startsWith(s, "$$")) s.erase(0, 1);		// how a text that begins with $ is sent
		else if (startsWith(s, "$")) return "";		// a reference to another row; none of the short texts used here is one
		return shown(s);
	}

	static std::string names(const Json& list)
	{
		std::string out;
		for (auto& i : list["items"].a)
		{
			std::string n = text(i["name"]);
			if (!n.empty()) out += (out.empty() ? "" : ", ") + n;
		}
		return out;
	}

	static bool webAddress(const std::string& u) { return startsWith(u, "https://"); }

	static const char* const Months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

	std::string hourText(int h, int m)
	{
		return std::to_string(h % 12 ? h % 12 : 12) + (m ? ":" + twoDigits(m) : "") + (h < 12 ? " AM" : " PM");
	}

	// The last part of a set's address is its New York start time: 2026-12-23-2200
	static std::string slugTime(const std::string& s)
	{
		int y, mo, d, hm;
		if (sscanf(s.c_str(), "%4d-%2d-%2d-%4d", &y, &mo, &d, &hm) != 4 || mo < 1 || mo > 12 || hm < 0 || hm > 2359) return "";
		return std::string(Months[mo - 1]) + " " + std::to_string(d) + ", " + std::to_string(y) + ", " + hourText(hm / 100, hm % 100);
	}

	int64_t parseTime(const std::string& s)
	{
		struct tm t{};
		int n = 0;
		if (sscanf(s.c_str(), "%4d-%2d-%2dT%2d:%2d:%2d%n", &t.tm_year, &t.tm_mon, &t.tm_mday, &t.tm_hour, &t.tm_min, &t.tm_sec, &n) != 6) return 0;
		t.tm_year -= 1900;
		t.tm_mon--;
		int64_t r = timegm(&t);
		size_t i = n;
		if (i < s.size() && s[i] == '.') for (i++; i < s.size() && isdigit((unsigned char)s[i]); i++) {}
		int h, m;
		if (i < s.size() && (s[i] == '+' || s[i] == '-') && sscanf(s.c_str() + i + 1, "%2d:%2d", &h, &m) == 2) r -= (s[i] == '-' ? -1 : 1) * (h * 3600 + m * 60);
		return r;
	}

	static std::string key(const std::string& s);

	bool readSets(const std::string& body, SetPage& out)
	{
		std::string raw;
		Json j;
		if (!actionResult(body, raw) || !Json::parse(raw, j) || j["items"].type != Json::Array) return false;
		out.total = j["total"].num(0);
		out.next = j["pages"]["next"].str();
		int upTo = j["skip"].num(0) + (int)j["items"].a.size();		// a search has no cursor but a number of sets to skip
		if (j["pages"].type == Json::Null && !j["items"].a.empty() && upTo < out.total) out.next = std::to_string(upTo);
		for (auto& e : j["items"].a)
		{
			Set s;
			s.id = e["sys"]["id"].str();
			s.title = text(e["title"]);
			if (s.id.empty()) continue;
			if (s.title.empty()) s.title = text(e["show"]["name"]);
			if (s.title.empty()) s.title = "Untitled";
			s.url = e["transcodedFile"]["hls"].str();
			// Most sets still name the old storage, which refuses everyone. The site's own player does the same.
			static const std::string old = "https://link.storjshare.io/raw/jwsq4n44ptribk3anha5no2akolq/thelot-archive/";
			if (s.url.compare(0, old.size(), old) == 0) s.url = "https://cdn.thelotradio.com/" + s.url.substr(old.size());
			if (!webAddress(s.url)) s.url.clear();
			s.when = slugTime(e["slug"].str());
			s.artists = names(e["artists"]);
			s.genres = names(e["genres"]);
			s.location = text(e["location"]["name"]);
			s.show = text(e["show"]["name"]);
			if (!s.show.empty()) s.showKey = key(e["show"]["name"].str());
			int64_t from = parseTime(e["startTimestamp"].str()), to = parseTime(e["endTimestamp"].str());
			if (from && to > from) s.length = (double)(to - from);
			s.start = from;
			for (auto& i : (e["artists"]["items"].a.empty() ? e["show"]["artists"] : e["artists"])["items"].a)
				if (std::string k = key(i["name"].str()); !k.empty()) s.artistKeys.push_back(k);
			for (auto& t : e["tracklist"].a)
			{
				Track k;
				k.title = text(t["title"]);
				k.artist = text(t["artist"]);
				int64_t at = parseTime(t["timestamp"].str());
				if (!from || !at || (k.title.empty() && k.artist.empty()) || at > from + 24 * 3600) continue;
				k.at = std::max<double>(0, (double)(at - from));
				s.tracks.push_back(k);
			}
			std::stable_sort(s.tracks.begin(), s.tracks.end(), [](const Track& a, const Track& b) { return a.at < b.at; });
			out.sets.push_back(std::move(s));
		}
		return true;
	}

	// As the site has it, for its filter
	static std::string key(const std::string& s) { return startsWith(s, "$$") ? s.substr(1) : startsWith(s, "$") ? "" : s; }

	bool readNames(const std::string& body, NamePage& out)
	{
		std::string raw;
		Json j;
		if (!actionResult(body, raw) || !Json::parse(raw, j) || j["items"].type != Json::Array) return false;
		out.total = j["total"].num(0);
		for (auto& e : j["items"].a)
		{
			Name n;
			n.key = key(e["name"].str());
			n.name = text(e["name"]);
			if (n.name.empty() || n.key.empty()) continue;
			std::string who = names(e["artists"]), genres = names(e["genres"]);
			if (e["thisIsAResident"].boolean(false)) who = "Resident";
			if (lower(who) == lower(n.name)) who.clear();
			n.note = who + (who.empty() || genres.empty() ? "" : " \xC2\xB7 ") + genres;
			out.names.push_back(std::move(n));
		}
		return true;
	}

	bool readCounts(const std::string& body, NamePage& out)
	{
		std::string raw;
		Json j;
		if (!actionResult(body, raw) || !Json::parse(raw, j) || j.type != Json::Object) return false;
		for (auto& e : j.o)
		{
			Name n;
			n.key = e.first;
			n.name = text(Json(startsWith(e.first, "$") ? "$" + e.first : e.first));
			n.sets = e.second.num(0);
			if (!n.name.empty()) out.names.push_back(std::move(n));
		}
		out.total = (int)out.names.size();
		return true;
	}

	static size_t firstPlain(const std::string& s)
	{
		size_t i = 0;
		while (i < s.size() && !(s[i] >= '0' && s[i] <= '9') && !(s[i] >= 'A' && s[i] <= 'Z') && !(s[i] >= 'a' && s[i] <= 'z')) i++;
		return i;
	}

	int letterOf(const std::string& name)
	{
		std::string s = plain(name);
		size_t i = firstPlain(s);
		return i == s.size() || s[i] <= '9' ? 0 : (s[i] | 32) - 'a' + 1;
	}

	void mergeNames(std::vector<Name>& list, const std::vector<Name>& more)
	{
		// The same name can be written in two ways; the one with a known number of sets is the one the filter knows
		std::vector<std::pair<std::string, Name>> all;
		for (auto* v : {(const std::vector<Name>*)&list, &more})
			for (auto& n : *v)
			{
				std::string low = plain(n.name);
				all.push_back({std::string(1, (char)('A' + letterOf(n.name))) + low.substr(firstPlain(low)) + "\n" + low, n});
			}
		std::stable_sort(all.begin(), all.end(), [](auto& a, auto& b) { return a.first < b.first; });
		list.clear();
		std::string last;
		for (auto& i : all)
		{
			if (list.empty() || i.first != last) { list.push_back(std::move(i.second)); last = i.first; continue; }
			Name& n = list.back();
			if (i.second.sets > n.sets) { n.sets = i.second.sets; n.key = i.second.key; }
			if (n.note.empty()) n.note = i.second.note;
			n.picks += i.second.picks;
		}
	}

	std::string dayText(const std::string& day)
	{
		struct tm t{};
		if (sscanf(day.c_str(), "%4d-%2d-%2d", &t.tm_year, &t.tm_mon, &t.tm_mday) != 3 || t.tm_mon < 1 || t.tm_mon > 12) return "";
		static const char* const week[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
		int y = t.tm_year;
		t.tm_year -= 1900;
		t.tm_mon--;
		timegm(&t);		// works out the weekday
		return std::string(week[t.tm_wday]) + ", " + Months[t.tm_mon] + " " + std::to_string(t.tm_mday) + ", " + std::to_string(y);
	}

	std::string plainText(const std::string& h)
	{
		std::string s;
		for (size_t i = 0; i < h.size(); i++)
		{
			if (h[i] == '<')
			{
				size_t e = h.find('>', i);
				if (e == std::string::npos) break;
				std::string tag = lower(h.substr(i + 1, e - i - 1));
				if (startsWith(tag, "br") || startsWith(tag, "p") || startsWith(tag, "/p") || startsWith(tag, "li") || startsWith(tag, "div")) s += '\n';
				i = e;
				continue;
			}
			if (h[i] == '&')
			{
				static const std::pair<const char*, const char*> marks[] = {{"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&#39;", "'"}, {"&nbsp;", " "}};
				bool done = false;
				for (auto& m : marks) if (h.compare(i, strlen(m.first), m.first) == 0) { s += m.second; i += strlen(m.first) - 1; done = true; break; }
				if (done) continue;
			}
			s += h[i];
		}
		std::string out;
		for (size_t p = 0; p < s.size();)
		{
			size_t e = std::min(s.size(), s.find('\n', p));
			std::string line = s.substr(p, e - p);
			line = text(Json(startsWith(line, "$") ? "$" + line : line));
			p = e + 1;
			bool link = line.find(' ') == std::string::npos && (startsWith(line, "http") || startsWith(line, "www."));
			if (!line.empty() && !link) out += (out.empty() ? "" : "\n") + line;
		}
		return out;
	}

	bool readLive(const std::string& body, Live& out)
	{
		std::string raw;
		Json j;
		if (!actionResult(body, raw) || !Json::parse(raw, j) || j.a.empty()) return false;
		const Json& s = j.a[0];
		for (auto& src : s["src"].a)
			if (out.url.empty() && webAddress(src["src"].str())) out.url = src["src"].str();
		for (auto& e : s["schedule"].a)
		{
			Slot t;
			std::string a = e["start"].str(), b = e["end"].str();
			t.name = text(e["summary"]);
			t.start = parseTime(a);
			t.end = parseTime(b);
			t.day = a.substr(0, 10);
			t.offset = (int)(parseTime(a.substr(0, 19)) - t.start);
			std::string about = e["description"].str(), whole;
			if (about.size() < 8 && startsWith(about, "$") && !startsWith(about, "$$")) about = actionResult(body, whole, about.substr(1)) ? whole : "";	// long texts have their own row
			else if (startsWith(about, "$$")) about.erase(0, 1);
			t.about = plainText(about);
			if (t.name.empty() || !t.start || t.end <= t.start) continue;
			int h1 = 0, m1 = 0, h2 = 0, m2 = 0;
			if (sscanf(a.c_str(), "%*d-%*d-%*dT%d:%d", &h1, &m1) == 2 && sscanf(b.c_str(), "%*d-%*d-%*dT%d:%d", &h2, &m2) == 2)
				t.when = t.end - t.start >= 24 * 3600 ? "All day" : hourText(h1, m1) + " - " + hourText(h2, m2);
			out.slots.push_back(std::move(t));
		}
		std::stable_sort(out.slots.begin(), out.slots.end(), [](const Slot& a, const Slot& b) { return a.start < b.start; });
		return !out.url.empty();
	}

	static std::string asList(Json o)
	{
		Json a = Json::array();
		a.a.push_back(std::move(o));
		return a.dump();
	}

	// Texts that begin with $ have a special meaning to the site
	static std::string sent(const std::string& s) { return startsWith(s, "$") ? "$" + s : s; }

	std::string namesRequest(int limit, int skip, bool residents)
	{
		Json o = Json::object();
		o.set("limit", limit).set("skip", skip);
		if (residents) o.set("residents", true);
		return asList(o);
	}

	std::string searchRequest(const std::string& words, int limit, int skip)
	{
		Json o = Json::object();
		o.set("limit", limit).set("skip", skip).set("q", sent(words));
		return asList(o);
	}

	std::string countsRequest(Kind kind)
	{
		Json o = Json::object();
		o.set("facet", kind == Kind::Show ? "shows" : "artists");
		return asList(o);
	}

	std::string setsRequest(const std::string& cursor, bool newestFirst, int limit, Kind kind, const std::string& name, bool picks)
	{
		if (kind == Kind::Search) return searchRequest(name, limit, atoi(cursor.c_str()));
		Json o = Json::object();
		o.set("limit", limit);
		if (!cursor.empty()) o.set("cursor", cursor);
		o.set("order", newestFirst ? "date:desc" : "date:asc");
		Json f = Json::object();
		if (kind != Kind::All)
		{
			Json l = Json::array();
			l.a.push_back(sent(name));
			f.set(kind == Kind::Show ? "shows" : "artists", l);
		}
		o.set("filters", f);
		o.set("staffChoice", picks);
		return asList(o);
	}

	// ---- shows with staff picks

	void countPicks(std::vector<Name>& shows, const std::vector<Set>& picks)
	{
		for (auto& s : picks)
		{
			if (s.showKey.empty()) continue;
			auto i = std::find_if(shows.begin(), shows.end(), [&](const Name& n) { return n.key == s.showKey; });
			if (i == shows.end()) i = shows.insert(i, {s.show, s.showKey, "", 0});
			i->picks++;
		}
	}

	std::string picksText(const std::vector<Name>& shows, int64_t clock)
	{
		Json at(0), list = Json::array(), j = Json::object();
		at.n = (double)clock;
		for (auto& n : shows) list.a.push_back(std::move(Json::object().set("name", n.name).set("key", n.key).set("picks", n.picks)));
		return j.set("at", at).set("shows", list).dump() + "\n";
	}

	bool readPicks(const std::string& text, int64_t clock, std::vector<Name>& shows)
	{
		Json j;
		if (!Json::parse(text, j) || j["at"].type != Json::Number) return false;
		double age = (double)clock - j["at"].n;
		if (age < 0 || age >= 24 * 3600) return false;		// below 0: the clock was wrong then, or is now
		shows.clear();
		for (auto& e : j["shows"].a)
		{
			Name n{e["name"].str(), e["key"].str(), "", 0, e["picks"].num(0)};
			if (!n.name.empty() && !n.key.empty() && n.picks > 0) shows.push_back(std::move(n));
		}
		return !shows.empty();
	}

	std::vector<std::string> scriptPaths(const std::string& html)
	{
		std::vector<std::string> out;
		const std::string start = "src=\"/_next/static/";
		for (size_t i = html.find(start); i != std::string::npos; i = html.find(start, i + 1))
		{
			size_t a = i + 5, e = html.find('"', a);
			if (e == std::string::npos) break;
			std::string p = html.substr(a, e - a);
			if (p.find(".js") != std::string::npos && p.size() < 300 && std::find(out.begin(), out.end(), p) == out.end()) out.push_back(p);
		}
		return out;
	}

	// ...("40bcf0...",e.callServer,void 0,e.findSourceMapURL,"getEpisodes")
	std::string findAction(const std::string& js, const std::string& name)
	{
		const std::string want = "\"" + name + "\")", mark = "createServerReference)(\"";
		for (size_t i = js.find(want); i != std::string::npos; i = js.find(want, i + 1))
		{
			size_t a = js.rfind(mark, i);
			if (a == std::string::npos || i - a > 300) continue;
			a += mark.size();
			std::string id = js.substr(a, js.find('"', a) - a);
			if (id.size() >= 20 && id.size() <= 80 && id.find_first_not_of("0123456789abcdef") == std::string::npos) return id;
		}
		return "";
	}

	std::string clockText(double sec)
	{
		int s = (int)std::max(0.0, sec);
		return (s >= 3600 ? std::to_string(s / 3600) + ":" + twoDigits(s / 60 % 60) : std::to_string(s / 60)) + ":" + twoDigits(s % 60);
	}

	std::string lengthText(double sec)
	{
		int m = (int)std::lround(sec / 60);
		if (m <= 0) return "";
		return (m >= 60 ? std::to_string(m / 60) + " h" : "") + (m >= 60 && m % 60 ? " " : "") + (m % 60 ? std::to_string(m % 60) + " min" : "");
	}
}
