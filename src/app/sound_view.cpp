// The sound output button, and its pages on the bottom screen.
#include "views.h"
#include "ui/art.h"
#include <algorithm>

namespace ba
{
	namespace
	{
		constexpr Color Panel = rgb(0x1C1C1C), Line = rgb(0x333333), Text = rgb(0xF4F2EC), Dim = rgb(0xA6A39B);

		// A loudspeaker with two waves, 24 by 20
		void sign(Canvas& c, int x, int cy, Color col)
		{
			c.fill({x, cy - 4, 5, 8}, col);
			for (int i = 0; i < 6; i++) c.fill({x + 5 + i, cy - 4 - i, 1, 8 + 2 * i}, col);
			c.fill({x + 14, cy - 4, 2, 8}, col);
			c.fill({x + 19, cy - 8, 2, 16}, col);
		}

		void row(Canvas& c, int y, bool cursor, bool chosen, const std::string& name, const std::string& sub, bool opens)
		{
			if (cursor)
			{
				c.roundRect({6, y + 2, 628, lay::SoundRowH - 4}, Panel, 10);
				c.fill({6, y + 12, 4, lay::SoundRowH - 24}, accentColor());
			}
			c.text(name, 22, y + (sub.empty() ? 30 : 20), Font::Body, chosen ? accentColor() : Text, Align::Left, 550);
			c.text(sub, 22, y + 43, Font::Small, Dim, Align::Left, 550);
			if (opens) c.pixels(art::play, 612, y + 30, Dim);
			else if (chosen) c.pixels(art::check, 612, y + 30, accentColor());
		}
	}

	void drawSoundButton(Canvas& c, const Sound& s, Rect r, bool named)
	{
		Color col = s.there() || s.onBlue() ? accentColor() : Text;
		c.roundRect(r, Panel, 12);
		int cy = r.y + r.h / 2;
		if (!named) { sign(c, r.x + r.w / 2 - 11, cy, col); return; }
		int w = std::min(c.width(s.name(), Font::Small), r.w - 54), x = r.x + (r.w - w - 30) / 2;
		sign(c, x, cy, col);
		c.text(s.name(), x + 30, cy, Font::Small, col, Align::Left, r.w - 54);
	}

	namespace
	{
		void question(Canvas& c, const Sound& s)
		{
			bool swap = s.page() == Sound::Page::BlueSwap;
			c.text(swap ? "Switch to " + s.picking().name + "?" : "Turn Bluetooth on?", 320, 160, Font::Title, Text, Align::Center, 600);
			std::string note = !swap ? "It stays on until you turn it off in BananaOS Settings" : s.bluetooth().audio.empty() ? "" : "Disconnects " + s.bluetooth().audioName;
			c.text(note, 320, 204, Font::Small, Dim, Align::Center, 600);
			const char* yes = swap ? "Switch" : "Turn on";
			auto key = [&](Rect r, Color back, Color ink, const char* t) { c.roundRect(r, back, 14); c.text(t, r.x + r.w / 2, r.y + r.h / 2, Font::Body, ink, Align::Center); };
			key(lay::soundYes, accentColor(), inkColor(), yes);
			key(lay::soundNo, Panel, Text, "Cancel");
			drawHints(c, {{"A", yes}, {"B", "Cancel"}});
		}

		void outputs(Canvas& c, const Sound& s)
		{
			auto v = s.outs();
			const BtState& b = s.bluetooth();
			for (int i = 0; i < (int)v.size(); i++)
			{
				bool chosen = v[i] == s.outNow();
				std::string name = "This device's speaker", sub;
				if (v[i] == Sound::Out::AirPlay)
				{
					name = "AirPlay speaker";
					sub = !s.airplay() ? "Choose one on your Wi-Fi" : (s.there() ? "" : "Not answering · ") + s.speaker().name;
				}
				else if (v[i] == Sound::Out::Blue)
				{
					name = "Bluetooth";
					sub = !b.audio.empty() ? b.audioName : b.on || b.starting ? "Headphones and speakers" : "Off";
				}
				else if (!b.audio.empty()) sub = "Disconnects " + b.audioName;
				row(c, lay::soundList.y + i * lay::SoundRowH, s.cursor() == i, chosen, name, sub, v[i] != Sound::Out::Device);
			}
			if (!s.hasVolume()) { drawHints(c, {{"A", "Choose"}, {"B", "Back"}}); return; }
			c.text("Volume of " + (s.onBlue() ? b.audioName : s.speaker().name), 320, 266, Font::Small, Dim, Align::Center, 600);
			for (const Rect* r : {&lay::quieter, &lay::louder})
			{
				c.roundRect(*r, Panel, 12);
				int cx = r->x + r->w / 2, cy = r->y + r->h / 2;
				c.fill({cx - 9, cy - 1, 18, 3}, Text);
				if (r == &lay::louder) c.fill({cx - 1, cy - 9, 3, 18}, Text);
			}
			int w = lay::level.w * s.volume() / 100;
			c.fill(lay::level, Line);
			c.fill({lay::level.x, lay::level.y, w, lay::level.h}, accentColor());
			c.roundRect({lay::level.x + w - 9, lay::level.y - 5, 18, 18}, Text, 9);
			c.text(std::to_string(s.volume()) + "%", 320, 348, Font::Small, Dim, Align::Center);
			if (!s.onBlue()) c.text("Sound and picture start about 3 seconds after Play", 320, 400, Font::Small, Dim, Align::Center, 610);
			drawHints(c, {{"A", "Choose"}, {"Left Right", "Volume"}, {"B", "Back"}});
		}

		void blueList(Canvas& c, const Sound& s)
		{
			const BtState& b = s.bluetooth();
			int n = (int)b.devices.size();
			bool onBusy = false;
			c.clip(&lay::blueList);
			for (int i = 0; i <= n; i++)
			{
				int y = lay::blueList.y + (int)(i * lay::SoundRowH - s.scrolled());
				if (i == n) { row(c, y, i == s.cursor(), false, b.starting ? "Turning Bluetooth on..." : b.searching ? "Searching..." : "Search again", "", false); break; }
				const BtDevice& d = b.devices[i];
				bool busy = d.mac == b.busy;
				onBusy |= busy && i == s.cursor();
				row(c, y, i == s.cursor(), d.mac == b.audio && s.onBlue(), d.name, busy ? b.stopping ? "Canceling..." : "Connecting..." : d.connected ? "Connected" : d.paired ? "Paired" : "Not paired", false);
			}
			c.clip(nullptr);
			std::string note = s.notice();
			if (!note.empty()) {}
			else if (!b.busy.empty()) note = b.stopping ? "" : "This can take up to a minute";
			else if (s.cursor() < n) note = b.devices[s.cursor()].paired ? "" : "Put it in pairing mode first, then press A";
			else if (!b.starting) note = "Not listed? Put it in pairing mode, then search";
			c.text(note, 320, 418, Font::Small, s.notice().empty() ? Dim : Text, Align::Center, 610);
			const char* does = onBusy ? b.stopping ? nullptr : "Cancel" : !b.busy.empty() || b.starting ? nullptr
				: s.cursor() == n ? b.searching ? nullptr : "Search" : s.onBlue() && b.devices[s.cursor()].mac == b.audio ? nullptr : "Connect";
			if (does) drawHints(c, {{"A", does}, {"B", "Back"}});
			else drawHints(c, {{"B", "Back"}});
		}
	}

	void drawSoundPage(Canvas& c, const Sound& s)
	{
		using Page = Sound::Page;
		Page p = s.page();
		c.pixels(art::back, 22, 23, accentColor());
		c.text(p == Page::Output ? "Sound output" : p == Page::Speakers ? "AirPlay speakers" : "Bluetooth", 40, 23, Font::Body, Text);
		if (p == Page::BlueOn || p == Page::BlueSwap) { question(c, s); return; }
		if (p == Page::Blue) { blueList(c, s); return; }
		if (!s.notice().empty()) c.text(s.notice(), 624, 23, Font::Small, Dim, Align::Right, 370);
		if (p == Page::Output) { outputs(c, s); return; }
		auto& found = s.receivers();
		if (found.empty())
		{
			c.text(s.foundNone() ? "No AirPlay speakers found" : "Looking for speakers...", 320, 210, Font::Body, Text, Align::Center);
			if (s.foundNone()) c.text("Use the same Wi-Fi as the speakers. Still looking", 320, 246, Font::Small, Dim, Align::Center, 610);
			drawHints(c, {{"B", "Back"}});
			return;
		}
		c.clip(&lay::soundList);
		for (int i = 0; i < (int)found.size(); i++)
		{
			const Receiver& r = found[i];
			std::string sub = r.model();
			if (r.asksCode()) sub += std::string(sub.empty() ? "" : " · ") + "may need a code, which is not supported";
			row(c, lay::soundList.y + (int)(i * lay::SoundRowH - s.scrolled()), i == s.cursor(), s.airplay() && r.id == s.speaker().id, r.name, sub, false);
		}
		c.clip(nullptr);
		drawHints(c, {{"A", "Choose"}, {"B", "Back"}});
	}
}
