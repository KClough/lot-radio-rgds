#include "app/visual_page.h"
#include "core/text.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace ba
{
	static std::string number(int n) { std::string s = std::to_string(n); for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert(i, ","); return s; }
	static std::string visuals(int n) { return number(n) + (n == 1 ? " visual" : " visuals"); }

	void VisualPage::open() { at = Page::Main; asked = Engine::All; letGo(); }
	void VisualPage::shut()
	{
		if (at == Page::Browse || at == Page::Search) plan.leave();
		at = Page::Shut;
		levels.clear();
		letGo();
	}

	std::string VisualPage::placeText() const
	{
		if (auto e = plan.coming()) return std::string(info(*e).title) + " is getting ready...";
		auto now = plan.now();
		if (!now) return "They begin when something plays";
		std::string t = info(now->engine).title;
		if (auto p = plan.place()) return t + " · " + p->words;
		if (std::string w = plan.words(); !w.empty()) return t + " · " + w;
		return cat.placeOf(*now);
	}

	// ---- the first page

	void VisualPage::press(int i)
	{
		if (i == 0) plan.step(-1);
		else if (i == 1) plan.lock(!plan.isLocked());
		else if (i == 2) plan.favorite();
		else plan.step(1);
	}

	// Everything of this engine; only the group that is on; favorites; browse
	void VisualPage::plays(int i)
	{
		if (i == 0) plan.play(Source());
		else if (i == 1)
		{
			auto now = plan.now();
			if (!now) return;
			for (const Shelf& s : cat.shelves(now->engine)) if (std::find(s.members.begin(), s.members.end(), now->number) != s.members.end())
			{
				for (const Shelf& k : s.inner) if (std::find(k.members.begin(), k.members.end(), now->number) != k.members.end()) { plan.play(plan.source(Source::Only, now->engine, {s.title, k.title})); return; }
				plan.play(plan.source(Source::Only, now->engine, {s.title}));
				return;
			}
		}
		else if (i == 2) { if (!plan.stars().empty()) plan.play(plan.favorites(Source::Favorites)); }
		else browse();
	}

	void VisualPage::engine(int i)
	{
		const Engine e = (Engine)i;
		asked = cat.has(e) ? Engine::All : e;
		plan.choose(e);
	}

	void VisualPage::flash()
	{
		if (cat.limit) at = Page::Warning;		// first somebody has to read what that means
		else plan.setLimit(true);
	}

	// ---- browse

	void VisualPage::browse()
	{
		plan.browse();
		levels.clear();
		Level l;
		l.title = "All visuals";
		if (!plan.stars().empty()) l.rows.push_back({Row::Stars, "Favorites", visuals((int)plan.stars().size()), plan.favorites(Source::List), {}});
		for (Engine e : cat.engines())
		{
			Source s = plan.source(Source::List, e);
			if (plan.now() && plan.now()->engine == e) l.cursor = (int)l.rows.size();
			l.rows.push_back({Row::Of, info(e).title, visuals((int)cat.open(s.picks).size()) + " · " + info(e).about, s, {}});
		}
		levels.push_back(std::move(l));
		at = Page::Browse;
		fit();
	}

	void VisualPage::enter(const Source& s, const std::string& title)
	{
		Level l;
		l.title = title;
		l.source = s;
		const auto open = cat.open(s.picks);
		const auto now = plan.now();
		const std::vector<Shelf>* groups = nullptr;
		if (s.engine != Engine::All && s.query.empty())
		{
			if (s.path.empty()) { if (cat.shelves(s.engine).size() > 1) groups = &cat.shelves(s.engine); }
			else if (s.path.size() == 1) for (const Shelf& x : cat.shelves(s.engine)) if (x.title == s.path[0] && !x.inner.empty()) groups = &x.inner;
		}
		if (!open.empty()) l.rows.push_back({Row::Shuffle, "Shuffle " + title, visuals((int)open.size()) + ", one after the other", s, {}});
		if (groups) for (const Shelf& g : *groups)
		{
			auto path = s.path;
			path.push_back(g.title);
			Source in = plan.source(Source::List, s.engine, path);
			const int n = (int)cat.open(in.picks).size();
			if (!n) continue;
			if (now && now->engine == s.engine && std::find(g.members.begin(), g.members.end(), now->number) != g.members.end()) l.cursor = (int)l.rows.size();
			l.rows.push_back({Row::Group, g.title, visuals(n), in, {}});
		}
		else for (const Pick& p : open)
		{
			if (now && *now == p) l.cursor = (int)l.rows.size();
			l.rows.push_back({Row::One, cat.name(p), s.engine == Engine::All || !s.query.empty() ? cat.placeOf(p) : "", s, p});
		}
		levels.push_back(std::move(l));
		fit();
	}

	void VisualPage::activate()
	{
		if (levels.empty() || levels.back().rows.empty()) return;
		const Row r = levels.back().rows[levels.back().cursor];
		look = 0;
		if (r.kind == Row::Stars || r.kind == Row::Of || r.kind == Row::Group) { enter(r.source, r.title); return; }
		Source s = r.source;
		if (r.kind == Row::Shuffle && s.query.empty())
		{
			s = s.engine == Engine::All ? plan.favorites(Source::Favorites) : s.path.empty() ? Source() : plan.source(Source::Only, s.engine, s.path);
			const Engine e = r.source.engine;
			plan.leave();
			if (s.kind == Source::Everything) { plan.choose(e); if (plan.what().kind != Source::Everything) plan.play(s); }
			else plan.play(s);
		}
		else if (r.kind == Row::Shuffle) { s.kind = Source::Only; plan.leave(); plan.play(s); }
		else plan.play(s, r.pick);
		levels.clear();
		at = Page::Main;
	}

	void VisualPage::fit()
	{
		if (levels.empty()) return;
		Level& l = levels.back();
		const int n = (int)l.rows.size();
		l.cursor = std::max(0, std::min(n - 1, l.cursor));
		const double y = l.cursor * lay::VisRowH, h = lay::visList.h;
		l.scroll = std::max(y + lay::VisRowH - h, std::min(y, l.scroll));
		l.scroll = std::max(0.0, std::min(n * (double)lay::VisRowH - h, l.scroll));
	}

	void VisualPage::move(int d)
	{
		if (levels.empty()) return;
		levels.back().cursor += d;
		fit();
		look = 1;		// tick() gives it the time
	}

	// ---- search

	void VisualPage::type(int k)
	{
		if (k == KeyPad::Go) { results(); return; }
		if (k == KeyPad::Delete) { if (query.empty()) return; query.pop_back(); }
		else if (query.size() >= 40 || (k == KeyPad::Space && (query.empty() || query.back() == ' '))) return;
		else query += (char)k;
		hits = (int)cat.find(query).size();
	}

	void VisualPage::results()
	{
		if (!hits) return;
		levels.resize(1);
		enter(plan.found(trim(query)), "\"" + trim(query) + "\"");
		at = Page::Browse;
	}

	// ---- buttons

	void VisualPage::button(Btn b, int64_t now, bool repeat)
	{
		if (at == Page::Warning)
		{
			if (repeat) return;
			if (b == Btn::X) { plan.setLimit(false); at = Page::Main; }		// not the button that is pressed without reading
			else if (b == Btn::A || b == Btn::B) at = Page::Main;
			return;
		}
		if (at == Page::Search)
		{
			if (keys.move(b)) return;
			if (b == Btn::B) { if (!query.empty()) type(KeyPad::Delete); else if (!repeat) at = Page::Browse; return; }
			if (repeat) return;
			if (b == Btn::A) type(keys.key());
			else if (b == Btn::Y) type(KeyPad::Space);
			else if (b == Btn::X) results();
			return;
		}
		if (at == Page::Browse)
		{
			fling = 0;
			if (b == Btn::Up || b == Btn::Down)
			{
				Level& l = levels.back();
				int n = (int)l.rows.size(), d = b == Btn::Up ? -1 : 1;
				if (!repeat && n && (l.cursor + d < 0 || l.cursor + d >= n)) d = d < 0 ? n : -n;		// round at the ends
				move(d);
			}
			else if (b == Btn::Left || b == Btn::Right) move(b == Btn::Left ? -6 : 6);
			else if (repeat) return;
			else if (b == Btn::L || b == Btn::R) move(b == Btn::L ? -60 : 60);
			else if (b == Btn::A) activate();
			else if (b == Btn::X) { at = Page::Search; look = 0; }
			else if (b == Btn::Y) { if (plan.now()) plan.favorite(); }
			else if (b == Btn::B)
			{
				look = 0;
				if (levels.size() > 1) { levels.pop_back(); fit(); }
				else { plan.leave(); levels.clear(); at = Page::Main; }
			}
			return;
		}
		if ((b == Btn::Left || b == Btn::Right))
		{
			if (repeat) return;		// tick() looks how long it is held
			holding = now; again = 0; held = b; way = b == Btn::Left ? -1 : 1;
			return;
		}
		if (repeat) return;
		if (b == Btn::Up || b == Btn::Down) { asked = Engine::All; plan.flip(b == Btn::Up ? -1 : 1); }
		else if (b == Btn::L || b == Btn::R)
		{
			const int k = plan.what().kind == Source::Only ? 1 : plan.what().kind == Source::Favorites ? 2 : 0, many = plan.stars().empty() ? 2 : 3;
			plays((k + (b == Btn::L ? many - 1 : 1)) % many);
		}
		else if (b == Btn::A) press(1);
		else if (b == Btn::Y) press(2);
		else if (b == Btn::R2) press(3);
		else if (b == Btn::X) browse();
		else if (b == Btn::Select) flash();
		else if (b == Btn::B) shut();
	}

	void VisualPage::release(Btn b, int64_t)
	{
		if (!holding || b != held) return;
		holding = 0;
		if (!again) plan.step(way);
	}

	bool VisualPage::tick(int64_t now)
	{
		bool changed = false;
		if (holding && now >= (again ? again : holding + HoldMs))
		{
			if (!plan.jump(way) && !again) plan.step(way);
			again = now + AgainMs;
			changed = true;
		}
		if (look == 1) look = now + LookMs;
		if (look > 1 && now >= look)		// a pause on a name shows it
		{
			look = 0;
			if (at == Page::Browse && !levels.empty() && levels.back().cursor < (int)levels.back().rows.size())
				if (auto& r = levels.back().rows[levels.back().cursor]; r.kind == Row::One) { plan.look(r.pick); changed = true; }
		}
		if (fling && drag == Drag::None && !levels.empty())
		{
			Level& l = levels.back();
			const double dt = std::min<int64_t>(50, now - flingAt) / 1000.0, was = l.scroll, most = std::max(0.0, l.rows.size() * (double)lay::VisRowH - lay::visList.h);
			flingAt = now;
			l.scroll = std::max(0.0, std::min(most, l.scroll + fling * dt));
			fling *= std::pow(0.05, dt);
			if (std::fabs(fling) < 20 || l.scroll == was) fling = 0;
			changed = true;
		}
		return changed;
	}

	// ---- touch

	void VisualPage::touch(Touch t, int x, int y, int64_t now)
	{
		if (t == Touch::Down)
		{
			downX = x; downY = lastY = y;
			moveAt = now;
			fling = 0;
			drag = Drag::Press;
			if (at == Page::Search && Rect{4, 142, 632, 300}.has(x, y))		// keys work when the finger lands
			{
				drag = Drag::None;
				keys.col = std::min(KeyPad::Cols - 1, (x - 4) * KeyPad::Cols / 632);
				keys.row = std::min(KeyPad::Rows - 1, (y - 142) / 60);
				type(keys.key());
			}
			if (at == Page::Main) for (int i : {0, 3}) if (lay::visKey[i].has(x, y)) { drag = Drag::None; holding = now; again = 0; held = Btn::None; way = i ? 1 : -1; }
			return;
		}
		if (t == Touch::Move)
		{
			if (at != Page::Browse || levels.empty()) return;
			if (drag == Drag::Press && std::abs(y - downY) > 10 && lay::visList.has(downX, downY)) drag = Drag::List;
			if (drag != Drag::List) return;
			Level& l = levels.back();
			l.scroll = std::max(0.0, std::min(std::max(0.0, l.rows.size() * (double)lay::VisRowH - lay::visList.h), l.scroll + lastY - y));
			if (now > moveAt) fling = 0.6 * fling + 0.4 * (lastY - y) * 1000.0 / (now - moveAt);
			moveAt = now;
			lastY = y;
			return;
		}
		if (holding && held == Btn::None) { holding = 0; if (!again) plan.step(way); return; }
		const Drag was = drag;
		drag = Drag::None;
		flingAt = now;
		if (now - moveAt > 80) fling = 0;
		if (was != Drag::Press) return;
		x = downX; y = downY;
		switch (at)
		{
		case Page::Warning:
			if (lay::visYes.has(x, y)) at = Page::Main;
			else if (lay::visNo.has(x, y)) { plan.setLimit(false); at = Page::Main; }
			break;
		case Page::Search:
			if (lay::visBack.has(x, y)) at = Page::Browse;
			else if (Rect{572, 88, 56, 46}.has(x, y)) { query.clear(); hits = 0; }
			break;
		case Page::Browse:
			if (lay::visBack.has(x, y)) button(Btn::B, now, false);
			else if (lay::visFind.has(x, y)) button(Btn::X, now, false);
			else if (lay::visList.has(x, y))
			{
				const int i = int((y - lay::visList.y + levels.back().scroll) / lay::VisRowH);
				if (i < (int)levels.back().rows.size()) { levels.back().cursor = i; activate(); }
			}
			break;
		case Page::Main:
			if (lay::visBack.has(x, y)) { shut(); break; }
			for (int i = 1; i < 3; i++) if (lay::visKey[i].has(x, y)) press(i);
			for (int i = 0; i < 4; i++) if (lay::visPlays[i].has(x, y)) { plays(i); return; }
			for (int i = 0; i <= Engines; i++) if (lay::visEngine(i).has(x, y)) engine(i);
			if (lay::visFlash.has(x, y)) flash();
			break;
		default: break;
		}
	}
}
