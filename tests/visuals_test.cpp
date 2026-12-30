// What the visuals show, and what comes next: visuals-test <share> <own>
#include "core/visuals.h"
#include <algorithm>
#include <cstdio>
#include <set>
using namespace ba;
static int bad = 0;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); bad++; } } while (0)

int main(int, char** a)
{
	Pack pack;
	CHECK(pack.open(std::string(a[1]) + "/visuals.pack"));
	CHECK(pack.size() == 10329);
	CHECK(pack.text(0).size() > 100 && pack.text(10328).size() > 100 && pack.text(10329).empty() && pack.text(-1).empty());
	Catalogue c;
	c.load(a[1], a[2]);
	CHECK(c.engines().size() == 8);
	CHECK(c.count(Engine::MilkDrop) == 10329 && c.count(Engine::Vlm) == 90 && c.count(Engine::Vlm2) == 152 && c.count(Engine::Neon) == 100 && c.count(Engine::TripATron) == 65);
	for (Engine e : c.engines())		// each visual is in one group, and those inside a group are the group
	{
		std::set<int> seen;
		size_t n = 0;
		for (auto& s : c.shelves(e)) { n += s.members.size(); seen.insert(s.members.begin(), s.members.end()); size_t in = 0; for (auto& i : s.inner) in += i.members.size(); CHECK(s.inner.empty() || in <= s.members.size()); }
		CHECK(n == (size_t)c.count(e) && seen.size() == n);
	}
	CHECK(!c.comes({Engine::Neon, 1}) && c.comes({Engine::Neon, 0}));
	CHECK(c.find("x").empty());
	auto f = c.find("lasers trip");
	CHECK(!f.empty() && f[0].engine == Engine::TripATron);
	CHECK(c.placeOf({Engine::Vlm, 20}) == "Virtual Light Machine, Bank 3");
	CHECK(c.placeOf({Engine::Psychedelia, 0}) == "Psychedelia");

	{
		Plan p(c, 1);
		p.begin();
		CHECK(!p.now() && p.coming() == Engine::MilkDrop);
		p.ready(Engine::MilkDrop);
		CHECK(p.now() && !p.coming() && p.now()->engine == Engine::MilkDrop);
		auto one = *p.now();
		p.step(1);
		auto two = *p.now();
		CHECK(two != one);
		p.step(-1); CHECK(*p.now() == one);
		p.step(-1); CHECK(*p.now() == one);
		p.step(1); CHECK(*p.now() == two);
		p.over(); CHECK(*p.now() != two);
		p.lock(true);
		auto held = *p.now();
		p.over(); p.leaves();
		CHECK(p.isLocked() && p.stays() && *p.now() == held);
		CHECK(p.jump(1) && !p.isLocked() && p.place());
		p.lock(true); p.step(1); CHECK(!p.isLocked());

		// Another engine gets ready while the picture goes on
		auto was = *p.now();
		p.choose(Engine::Vlm);
		CHECK(p.coming() == Engine::Vlm && *p.now() == was);
		p.step(-1); CHECK(!p.coming() && *p.now() == was);
		p.step(1); CHECK(p.coming() == Engine::Vlm);
		p.ready(Engine::Vlm);
		CHECK(p.now()->engine == Engine::Vlm);
		CHECK(p.place() && p.place()->of == 8 && p.place()->words.find("Bank ") == 0);
		auto v = *p.now();
		p.choose(Engine::MilkDrop); CHECK(*p.now() == was);
		p.choose(Engine::Vlm); CHECK(*p.now() == v);
		p.flip(-1); CHECK(p.engine() == Engine::MilkDrop);
		p.flip(-1); CHECK(p.engine() == Engine::All && !p.place());

		// Each once before one comes again
		p.choose(Engine::Vlm);
		std::set<int> seen;
		int many = 0;
		for (int i = 0; i < 90; i++) many += c.comes({Engine::Vlm, i});
		for (int i = 0; i < 2 * many; i++) { p.step(1); CHECK(c.comes(*p.now())); seen.insert(p.now()->number); }
		CHECK((int)seen.size() == many);

		// All: no engine more than twice in a row, each about as often
		for (Engine e : c.engines()) p.ready(e);
		p.choose(Engine::All);
		int count[Engines] = {}, same = 0;
		Engine last = Engine::All;
		for (int i = 0; i < 4000; i++) { p.over(); Engine e = p.now()->engine; count[(int)e]++; same = e == last ? same + 1 : 1; last = e; CHECK(same < 3 && c.comes(*p.now())); }
		for (int n : count) CHECK(n > 400 && n < 600);

		// Flashing
		c.limit = false;
		p.play(p.source(Source::List, Engine::Neon), Pick{Engine::Neon, 1});
		CHECK(p.now()->number == 1 && p.words() == "2 of 100, Neon");
		p.over(); CHECK(p.now()->number == 1);
		p.step(1); CHECK(p.now()->number == 2);
		p.step(-1); p.step(-1); p.step(-1); CHECK(p.now()->number == 99);
		p.setLimit(true); CHECK(p.now()->number == 99);
		p.play(p.source(Source::List, Engine::Neon), Pick{Engine::Neon, 1});
		c.limit = false; p.setLimit(true);
		CHECK(!c.hard(*p.now()) && c.comes(*p.now()));

		// A group only, and the next one
		p.play(p.source(Source::Only, Engine::Vlm, {"Bank 2"}));
		for (int i = 0; i < 50; i++) { p.over(); CHECK(p.now()->engine == Engine::Vlm && p.now()->number / 9 == 1); }
		CHECK(p.place()->words == "Only Bank 2 of 8" && p.words() == "Only Bank 2");
		CHECK(p.jump(1) && p.now()->number / 9 == 2 && p.what().path[0] == "Bank 3");
		for (int i = 0; i < 20; i++) { p.over(); CHECK(p.now()->number / 9 == 2); }
		auto milk = c.shelves(Engine::MilkDrop)[0];
		p.play(p.source(Source::Only, Engine::MilkDrop, {milk.title, milk.inner[0].title}));
		CHECK(p.what().picks.size() == milk.inner[0].members.size());
		CHECK(p.jump(1) && p.what().path == (std::vector<std::string>{milk.title, milk.inner[1].title}));

		// Favorites
		p.favorite(); CHECK(p.stars().size() == 1 && p.starred(*p.now()));
		auto fav = *p.now();
		p.play(p.favorites(Source::Favorites)); p.over(); CHECK(*p.now() == fav && p.words() == "Favorites");
		p.favorite(); CHECK(p.stars().empty() && p.what().kind == Source::Everything);

		auto open = c.open(p.source(Source::List, Engine::Colourspace, {"Bank 1"}).picks);
		const Pick five = open[4];
		const std::string place = "5 of " + std::to_string(open.size()) + ", Bank 1";
		CHECK(open.size() > 5 && open.size() <= 16);

		// Browse: a look is not part of the way back
		p.choose(Engine::Vlm); p.step(1);
		auto here = *p.now();
		p.browse(); p.look({Engine::Colourspace, 3}); CHECK(p.now()->engine == Engine::Colourspace);
		p.over(); CHECK(p.now()->number == 3);
		p.leave(); CHECK(*p.now() == here && !p.stays());
		p.browse(); p.look({Engine::Colourspace, 3}); p.play(p.source(Source::List, Engine::Colourspace, {"Bank 1"}), five);
		CHECK(*p.now() == five && p.engine() == Engine::Colourspace && p.words() == place);

		// Over a restart
		p.favorite(); p.lock(true); c.slow[{Engine::MilkDrop, 7}] = 3;
		Json j = Json::object(), k;
		p.save(j);
		CHECK(Json::parse(j.dump(), k));
		c.slow.clear();
		Plan q(c, 2);
		q.load(k); q.begin();
		CHECK(q.coming() == Engine::Colourspace && q.isLocked() && q.stars().size() == 1 && !c.comes({Engine::MilkDrop, 7}));
		q.ready(Engine::Colourspace);
		CHECK(*q.now() == five && q.isLocked() && q.what().kind == Source::List && q.words() == place);
		q.step(1); CHECK(*q.now() == open[5]);

		// Engines that stop
		q.lost(Engine::Colourspace);
		CHECK(q.what().kind == Source::Everything && q.coming() && *q.coming() != Engine::Colourspace);
		for (Engine e : c.engines()) q.lost(e);
		CHECK(!q.now() && !q.coming());
	}
	{
		Plan p(c, 3);		// a black one after a jump: the next one of the group. After a step back: further back
		p.choose(Engine::Vlm2); p.begin(); p.ready(Engine::Vlm2);
		CHECK(p.jump(1));
		int n = p.now()->number;
		p.leaves(); CHECK(p.now()->number == n + 1);
		p.step(1); p.step(1);
		p.step(-1); auto b = *p.now(); p.leaves(); CHECK(*p.now() != b); p.step(1); CHECK(*p.now() == b);
		Json j = Json::object();
		p.load(j);
		CHECK(p.engine() == Engine::MilkDrop && c.limit);
	}
	printf(bad ? "visuals: %d FAILED\n" : "visuals: ok\n", bad);
	return bad != 0;
}
