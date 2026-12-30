#include "visual_show.h"
#include "core/text.h"
#include "synths/light_synth.h"
#include <cstdio>
#include <dirent.h>
#include <fstream>
#include <sstream>
#include <sys/stat.h>

namespace ba
{
	namespace
	{
		std::string readAll(const std::string& f) { std::ifstream i(f, std::ios::binary); std::stringstream s; if (i) s << i.rdbuf(); return s.str(); }
		int64_t madeAt(const std::string& f) { struct stat s; return stat(f.c_str(), &s) ? 0 : (int64_t)s.st_mtime; }
	}

	VisualShow::VisualShow(Canvas& c, App& a, Player& p, std::shared_ptr<Speaker> speaker, const std::string& share, const std::string& data)
		: top(c), app(a), player(p), data(data), own(data + "/engines"), visuals(c.renderer(), std::move(speaker), a.vis.cat.pack, share, own)
	{
		mkdir(own.c_str(), 0755);
		app.vis.folder = "banana/lotradio/engines on the card";
		app.vis.cat.load(share, own);
		load();
		app.visualsOk = visuals.ok() && !app.vis.cat.engines().empty();
		seen = app.visualRev;
		planSeen = kept = app.vis.plan.revision;
		player.setVideo(!app.showVisuals());
		lookForFiles();
	}

	VisualShow::~VisualShow()
	{
		if (taking.joinable()) taking.join();
		save();
	}

	void VisualShow::load()
	{
		Json j;
		if (Json::parse(readAll(data + "/visuals.json"), j) && j.type == Json::Object)
		{
			app.visuals = j["on"].boolean(false);
			app.visualFull = j["full"].boolean(false);
		}
		else		// up to version 1.4
		{
			j = Json::object();
			int show = 0, full = 0;
			if (FILE* f = fopen((data + "/visuals.txt").c_str(), "r"))
			{
				if (fscanf(f, "visuals %d full %d", &show, &full) != 2) show = full = 0;
				fclose(f);
			}
			app.visuals = show;
			app.visualFull = full;
		}
		app.vis.plan.load(j);
	}

	void VisualShow::save()
	{
		saveAt = 0;
		Json j = Json::object();
		j.set("on", app.visuals).set("full", app.visualFull);
		app.vis.plan.save(j);
		const std::string file = data + "/visuals.json", part = file + ".part", text = j.dump(1);
		FILE* f = fopen(part.c_str(), "w");
		if (!f) return;
		bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
		ok = !fclose(f) && ok;
		if (ok) rename(part.c_str(), file.c_str());
		else remove(part.c_str());
	}

	void VisualShow::lookForFiles()
	{
		if (taking.joinable()) return;
		std::vector<std::pair<Engine, std::string>> files;
		if (DIR* d = opendir(own.c_str()))
		{
			while (dirent* e = readdir(d))
				for (int i = 0; i < Engines; i++)
				{
					const Engine x = (Engine)i;
					if (!info(x).file || lower(e->d_name) != info(x).file || app.vis.notes.count(x)) continue;
					const std::string file = own + "/" + e->d_name;
					if (!app.vis.cat.has(x) || madeAt(file) > madeAt(own + "/" + info(x).id + ".kept")) files.push_back({x, file});
				}
			closedir(d);
		}
		if (files.empty()) return;
		for (auto& f : files) app.vis.notes[f.first] = "Reading " + std::string(info(f.first).file) + "...";
		app.revision++;
		taking = std::thread([this, files] {
			for (auto& f : files)
			{
				std::string why = keepFile(f.first, f.second, own);
				SDL_Log("visuals: %s: %s", info(f.first).file, why.empty() ? "taken" : why.c_str());
				std::lock_guard<std::mutex> l(m);
				results.push_back({f.first, why});
			}
			std::lock_guard<std::mutex> l(m);
			taken = true;
		});
	}

	void VisualShow::takeFiles()
	{
		decltype(results) r;
		bool end;
		{ std::lock_guard<std::mutex> l(m); r.swap(results); end = taken; taken = false; }
		for (auto& [e, why] : r)
		{
			app.revision++;
			if (!why.empty()) { app.vis.notes[e] = std::string(info(e).file) + " can't be used: " + why; continue; }
			app.vis.notes[e] = "";
			app.vis.cat.learn(e, readAll(own + "/" + info(e).id + ".txt"));
			visuals.forget(e);
			app.vis.plan.imported(e);
			if (app.vis.asked == e) app.vis.asked = Engine::All;
		}
		if (end) taking.join();
	}

	bool VisualShow::update(int64_t now)
	{
		Plan& plan = app.vis.plan;
		Catalogue& cat = app.vis.cat;
		takeFiles();
		if (app.vis.shown() && !wasPage) { for (auto i = app.vis.notes.begin(); i != app.vis.notes.end();) i = cat.has(i->first) || taking.joinable() ? std::next(i) : app.vis.notes.erase(i); lookForFiles(); }
		wasPage = app.vis.shown();

		for (auto& n : visuals.news())
		{
			const bool mine = n.turn == plan.turn && plan.now() && plan.now()->engine == n.engine;		// not about one that has gone since
			if (n.what == Visualizer::News::Ready) plan.ready(n.engine);
			else if (n.what == Visualizer::News::Lost)
			{
				plan.lost(n.engine);
				if (!plan.now() && !plan.coming()) { app.visualsOk = false; app.revision++; }
			}
			else if (!mine) continue;
			else if (n.what == Visualizer::News::Over) plan.over();
			else if (n.what == Visualizer::News::Leaves) plan.leaves();
			else		// slow here: with fewer dots from now on, and MilkDrop's then not at all
			{
				const Pick p = *plan.now();
				int& level = cat.slow[p];
				level = std::min(level + 1, p.engine == Engine::MilkDrop ? 3 : 2);
				plan.revision++;
				if (level == 3) plan.leaves();
			}
		}
		if (app.visualsOk && !visuals.ok()) { app.visualsOk = false; app.revision++; }		// no OpenGL ES 3
		if (app.vis.shown() && !app.visualsOk) app.vis.shut();
		if (app.visualRev != seen) { seen = app.visualRev; moveUntil = now + 700; saveAt = now; }

		// The video stays until there is a visual to show, and the visuals stay until the video is back
		bool want = app.showVisuals(), was = on;
		if (want && app.active()) plan.begin();
		if (want && !wasWanted) helpUntil = 0;
		if (plan.turn != turn) { turn = plan.turn; moveUntil = now + 2500; nameUntil = now + 4000; }
		const std::pair<bool, bool> mark{plan.isLocked(), plan.now() && plan.starred(*plan.now())};
		if (mark != marks) { marks = mark; nameUntil = now + 4000; }
		if (plan.revision != planSeen) { planSeen = plan.revision; app.revision++; }
		if (plan.revision != kept && !saveAt) { kept = plan.revision; saveAt = now + 3000; }
		if (saveAt && now >= saveAt) save();

		if (auto p = plan.now())
		{
			auto s = cat.slow.find(*p);
			visuals.order({*p, plan.turn, plan.stays(), s == cat.slow.end() ? 0 : std::min(2, s->second)});
		}
		if (plan.coming() != prepared) { prepared = plan.coming(); if (prepared) visuals.prepare(*prepared); }
		if (prepared) moveUntil = now + 2500;

		player.setVideo(!(want && (visuals.has() || !player.picture())));
		on = app.active() && visuals.ok() && !player.picture() && (want || (visuals.has() && player.soundOnly()));
		// Paused: the picture stands still, but a new visual or size is still drawn
		bool still = app.state == State::Paused && visuals.has() && now >= moveUntil;
		visuals.run(app.active() && (want || on) && !still, app.visualFull);

		bool fresh = visuals.fresh() && on;
		SDL_Rect part{};
		SDL_Texture* t = on ? visuals.picture(part) : nullptr;
		top.setLive(on, t, part);
		if (t && !drawn && want) { nameUntil = now + 6500; helpUntil = now + 6500; }		// they begin
		drawn = t;
		wasWanted = want;
		const int name = !t || !want ? 0 : now < helpUntil ? 2 : now < nameUntil ? 1 : 0;
		const bool other = name != named;
		named = name;
		if (!want && !on) { visuals.release(); prepared.reset(); }		// the canvas no longer has the texture
		return fresh || on != was || other;
	}
}
