#include "visual_show.h"
#include <cstdio>

namespace ba
{
	VisualShow::VisualShow(Canvas& c, App& a, Player& p, std::shared_ptr<Speaker> speaker, const std::string& presets, const std::string& data)
		: top(c), app(a), player(p), file(data + "/visuals.txt"), visuals(c.renderer(), std::move(speaker), presets)
	{
		int show = 0, full = 0;
		if (FILE* f = fopen(file.c_str(), "r"))
		{
			if (fscanf(f, "visuals %d full %d", &show, &full) != 2) show = full = 0;
			fclose(f);
		}
		app.visuals = show;
		app.visualFull = full;
		app.visualsOk = visuals.ok();
		seen = app.visualRev;
		skipped = app.visualSkips;
		player.setVideo(!app.showVisuals());
	}

	void VisualShow::save() const
	{
		std::string part = file + ".part";
		FILE* f = fopen(part.c_str(), "w");
		if (!f) return;
		bool ok = fprintf(f, "visuals %d full %d\n", app.visuals, app.visualFull) > 0;
		ok = !fclose(f) && ok;
		if (ok) rename(part.c_str(), file.c_str());
		else remove(part.c_str());
	}

	bool VisualShow::update(int64_t now)
	{
		if (app.visualsOk && !visuals.ok()) { app.visualsOk = false; app.revision++; }		// projectM could not start
		if (app.visualSkips != skipped) { skipped = app.visualSkips; visuals.next(); moveUntil = now + 700; }
		if (app.visualRev != seen) { seen = app.visualRev; moveUntil = now + 700; save(); }

		// The video stays until there is a visual to show, and the visuals stay until the video is back
		bool want = app.showVisuals(), was = on;
		player.setVideo(!(want && (visuals.has() || !player.picture())));
		on = app.active() && visuals.ok() && !player.picture() && (want || (visuals.has() && player.soundOnly()));
		// Paused: the picture stands still, but a new visual or size is still drawn
		bool still = app.state == State::Paused && visuals.has() && now >= moveUntil;
		visuals.run(app.active() && (want || on) && !still, app.visualFull);

		bool fresh = visuals.fresh() && on;
		SDL_Rect part{};
		SDL_Texture* t = on ? visuals.picture(part) : nullptr;
		top.setLive(on, t, part);
		drawn = t;
		if (!want && !on) visuals.release();		// the canvas no longer has the texture
		return fresh || on != was;
	}
}
