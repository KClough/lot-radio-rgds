#include "sound.h"
#include "json.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>

namespace ba
{
	namespace { constexpr int64_t SeekSpeaker = 15000, LookPatience = 5000; constexpr int64_t ForgetAfter = 5000; constexpr size_t MostKept = 20; }

	void Sound::load()
	{
		std::ifstream f(path);
		std::string text((std::istreambuf_iterator<char>(f)), {});
		Json j;
		if (!Json::parse(text, j)) return;
		// "volume" is from when 100% was half of the speaker's scale: as loud as before, not twice as loud
		vol = std::max(0, std::min(100, j["level"].num(j["volume"].num(2 * vol) / 2)));
		// A file from before has one speaker and not its network. It is not used: it may be from another one
		for (auto& e : j["speakers"].a)
		{
			Receiver r;
			r.id = e["id"].str();
			r.name = e["name"].str();
			r.host = e["host"].str();
			r.txt = e["txt"].str();
			r.port = e["port"].num(0);
			std::string n = e["network"].str();
			if (!n.empty() && !r.id.empty() && !r.name.empty() && validHost(r.host) && r.port > 0 && r.port < 65536 && kept.size() < MostKept) kept.emplace_back(n, r);
		}
	}

	void Sound::save() const
	{
		Json j = Json::object(), all = Json::array();
		for (auto& k : kept)
		{
			Json e = Json::object();
			e.set("network", k.first).set("id", k.second.id).set("name", k.second.name).set("host", k.second.host).set("port", k.second.port).set("txt", k.second.txt);
			all.a.push_back(e);
		}
		j.set("level", vol).set("speakers", all);
		std::string tmp = path + ".new";
		{
			std::ofstream f(tmp);
			f << j.dump() << "\n";
			f.close();
			if (!f) { remove(tmp.c_str()); return; }
		}
		if (rename(tmp.c_str(), path.c_str())) remove(tmp.c_str());
	}

	void Sound::start()
	{
		if (!usable()) return;
		load();
		out.volume(vol);
	}

	void Sound::use(const Receiver* r, bool now)
	{
		on = r;
		if (r) chosen = *r;
		lost = false;
		seekUntil = 0;
		dirty = true;
		out.choose(r ? &chosen : nullptr, now);
	}

	void Sound::keep()
	{
		if (net.empty()) return;
		kept.erase(std::remove_if(kept.begin(), kept.end(), [&](const std::pair<std::string, Receiver>& k) { return k.first == net; }), kept.end());
		if (on) kept.emplace_back(net, chosen);
		if (kept.size() > MostKept) kept.erase(kept.begin());
		save();
	}

	void Sound::choose(const Receiver* r)
	{
		note.clear();
		use(r, true);
		if (onMove) onMove();
		forgetAt = 0;
		picked = net.empty();
		keep();
	}

	void Sound::arrived(int64_t now)
	{
		bool first = !begun;
		begun = true;
		home = net;
		if (picked) { picked = false; keep(); return; }
		const Receiver* r = nullptr;
		for (auto& k : kept) if (k.first == net) r = &k.second;
		if (!first && onBlue()) r = nullptr;		// headphones that are playing stay
		if (!out.usable() || (!r && !on)) return;
		if (!r) say(std::string("Playing ") + (bt.audio.empty() ? "here" : "on " + bt.audioName) + ": " + chosen.name + " is on another Wi-Fi", now, 6000);
		use(r, true);
		if (r) seekUntil = now + SeekSpeaker;		// its address may have changed
		if (onMove) onMove();
	}

	void Sound::giveUp(int64_t now)
	{
		use(nullptr, false);		// the sound is here already
		// If the network goes too, as before a sleep, it was not the speaker that left. It is then kept for the next time
		forgetAt = net.empty() ? 0 : now + ForgetAfter;
	}

	void Sound::slept()
	{
		forgetAt = 0;
		net.clear();
		if (!on) home.clear();		// what was lost only because of the sleep comes back
		again();
	}

	void Sound::again()
	{
		if (!usable()) return;
		if (lost) dirty = true;
		lost = false;
		if (out.usable()) out.again();
	}

	void Sound::setVolume(int v)
	{
		v = std::max(0, std::min(100, v));
		dirty = true;
		if (onBlue())
		{
			if (v != bt.volume) blue->setVolume(v);
			bt.volume = v;
			return;
		}
		if (v == vol) return;
		vol = v;
		out.volume(vol);
		save();
	}

	void Sound::volumeKey(int step, int64_t now, int level)
	{
		if (out.casting()) setVolume(vol + 5 * step);
		else if (onBlue() && level >= 0) { bt.volume = level; dirty = true; }		// BananaOS has set it already
		else return;
		say(name() + "  " + std::to_string(volume()) + "%", now, 1500);
	}

	std::vector<Sound::Out> Sound::outs() const
	{
		std::vector<Out> v{Out::Device};
		if (out.usable()) v.push_back(Out::AirPlay);
		if (canBlue()) v.push_back(Out::Blue);
		return v;
	}

	int Sound::rows() const { return pg == Page::Output ? (int)outs().size() : pg == Page::Speakers ? (int)found.size() : pg == Page::Blue ? (int)bt.devices.size() + 1 : 0; }

	std::string Sound::rowId(int i) const
	{
		if (i < 0 || i >= rows()) return "";
		if (pg == Page::Output) return std::to_string((int)outs()[i]);
		if (pg == Page::Speakers) return found[i].id;
		return i < (int)bt.devices.size() ? bt.devices[i].mac : "search";
	}

	void Sound::open()
	{
		pg = Page::Output;
		auto v = outs();
		cur = (int)(std::find(v.begin(), v.end(), outNow()) - v.begin());
		if (cur == (int)v.size()) cur = 0;
		scroll = 0;
		pressed = dragging = false;
		dirty = true;
	}

	void Sound::openBlue()
	{
		pg = Page::Blue;
		cur = 0;
		scroll = 0;
		steered = pressed = dragging = false;
	}

	void Sound::useBlue(const BtDevice& d)
	{
		blue->use(d);
		bt.busy = d.mac;
		steered = true;
	}

	void Sound::pick(int row, int64_t now)
	{
		dirty = true;
		if (row < 0 || row >= rows()) return;
		if (pg == Page::Output)
		{
			Out o = outs()[row];
			if (o == Out::AirPlay) { pg = Page::Speakers; found.clear(); late = false; cur = 0; scroll = 0; return; }
			if (o == Out::Blue)
			{
				if (bt.on || bt.starting) openBlue(); else pg = Page::BlueOn;
				return;
			}
			pg = Page::Shut;
			if (on) choose(nullptr);
			if (bt.audio.empty()) return;
			blueLeft = true;
			blue->leave();
			say("Disconnecting " + bt.audioName + "...", now, 2600);
		}
		else if (pg == Page::Speakers)
		{
			Receiver r = found[row];
			pg = Page::Shut;
			choose(&r);
		}
		else if (row < (int)bt.devices.size() && bt.devices[row].mac == bt.busy)
		{
			if (bt.stopping) return;
			blue->stop();
			bt.stopping = true;
		}
		else if (!bt.busy.empty() || bt.starting) return;
		else if (row == (int)bt.devices.size())
		{
			if (bt.searching) return;
			blue->search();
			bt.searching = steered = true;
		}
		else if (!bt.audio.empty() && bt.devices[row].mac != bt.audio) { pickedBlue = bt.devices[row]; pg = Page::BlueSwap; }
		else useBlue(bt.devices[row]);
	}

	void Sound::answer(bool yes, int64_t)
	{
		dirty = true;
		if (pg == Page::BlueOn)
		{
			if (!yes) { pg = Page::Output; return; }
			blue->turnOn();
			bt.starting = true;
			openBlue();
			return;
		}
		// The list again, with the cursor on the same device
		openBlue();
		for (size_t i = 0; i < bt.devices.size(); i++) if (bt.devices[i].mac == pickedBlue.mac) cur = (int)i;
		steered = true;
		follow();
		if (yes && bt.busy.empty()) useBlue(pickedBlue);
	}

	void Sound::scrollTo(double y)
	{
		scroll = std::max(0.0, std::min(y, (double)rows() * lay::SoundRowH - area().h));
		dirty = true;
	}

	void Sound::follow()
	{
		double top = cur * lay::SoundRowH;
		scrollTo(std::min(top, std::max(scroll, top + lay::SoundRowH - area().h)));
	}

	void Sound::button(Btn b, int64_t now, bool repeat)
	{
		dirty = true;
		if (asks())
		{
			if (!repeat && (b == Btn::A || b == Btn::B)) answer(b == Btn::A, now);
			else if (!repeat && b == Btn::X) pg = Page::Shut;
			return;
		}
		if ((b == Btn::Left || b == Btn::Right) && pg == Page::Output && hasVolume()) setVolume(volume() + (b == Btn::Left ? -5 : 5));
		else if (b == Btn::Up || b == Btn::Down)
		{
			cur = std::max(0, std::min(rows() - 1, cur + (b == Btn::Up ? -1 : 1)));
			steered = true;
			follow();
		}
		else if (repeat) return;
		else if (b == Btn::A) pick(cur, now);
		else if (b == Btn::B)
		{
			if (pg == Page::Output) { pg = Page::Shut; return; }
			auto v = outs();
			cur = (int)(std::find(v.begin(), v.end(), pg == Page::Speakers ? Out::AirPlay : Out::Blue) - v.begin());
			scroll = 0;
			pg = Page::Output;
		}
		else if (b == Btn::X) pg = Page::Shut;
	}

	void Sound::touch(Touch t, int x, int y, int64_t now)
	{
		auto rowAt = [&](int py) { return (int)((py - area().y + scroll) / lay::SoundRowH); };
		if (t == Touch::Down)
		{
			pressed = true;
			dragging = false;
			downX = x; downY = lastY = y;
			pressedId = !asks() && area().has(x, y) ? rowId(rowAt(y)) : "";
			return;
		}
		if (!pressed) return;
		if (t == Touch::Move)
		{
			if ((pg == Page::Speakers || pg == Page::Blue) && std::abs(y - downY) > 10 && area().has(downX, downY)) dragging = true;
			if (dragging) scrollTo(scroll + lastY - y);
			lastY = y;
			return;
		}
		pressed = false;
		if (dragging) return;
		if (lay::soundBack.has(downX, downY)) { button(Btn::B, now, false); return; }
		if (asks())
		{
			if (lay::soundYes.has(downX, downY)) answer(true, now);
			else if (lay::soundNo.has(downX, downY)) answer(false, now);
			return;
		}
		if (pg == Page::Output && hasVolume())
		{
			if (lay::quieter.has(downX, downY)) { setVolume(volume() - 5); return; }
			if (lay::louder.has(downX, downY)) { setVolume(volume() + 5); return; }
		}
		if (pressedId.empty() || !area().has(downX, downY) || rowId(rowAt(downY)) != pressedId) return;
		cur = rowAt(downY);
		steered = true;
		pick(cur, now);
	}

	void Sound::tickBlue(int64_t now)
	{
		if (!canBlue()) return;
		bool want = pg == Page::Blue || pg == Page::BlueSwap;
		if (want != blueLooks) { blueLooks = want; blue->look(want); }
		BtState s;
		if (blue->poll(s))
		{
			dirty = true;
			// The user's cursor stays on the same device, or on the search below them. Until it is moved it waits at the top
			std::string at = pg == Page::Blue && steered ? rowId(cur) : "";
			bool gone = !bt.audio.empty() && s.audio.empty();
			if (gone && !blueLeft && s.busy.empty() && !there()) say(bt.audioName + " disconnected", now, 5000);
			if (gone) blueLeft = false;
			if (bt.audio != s.audio && !there() && onMove) onMove();		// the sound device is opened anew
			bt = s;
			if (pg == Page::Blue)
			{
				cur = steered ? std::min(cur, rows() - 1) : 0;
				for (int i = 0; i < rows(); i++) if (!at.empty() && rowId(i) == at) cur = i;
				if (!dragging) follow();
			}
			if (want && !bt.on && !bt.starting) open();		// turned off in BananaOS, or it didn't turn on
		}
		BtEvent e;
		while (blue->done(e))
		{
			dirty = true;
			switch (e.err)
			{
			case BtErr::None:
				// The sound leaves the AirPlay speaker only now that the headphones are there
				if (on) choose(nullptr);
				blueLeft = false;
				if (pg == Page::Blue) pg = Page::Shut;
				say("Playing on " + e.name, now, 3000);
				break;
			case BtErr::Off: say("Bluetooth didn't turn on", now, 6000); break;
			case BtErr::Pair: say("Can't pair with " + e.name + ". Is it in pairing mode?", now, 6000); break;
			case BtErr::Connect: say("Can't connect to " + e.name + ". Is it on and nearby?", now, 6000); break;
			case BtErr::NoSound: say(e.name + " can't play sound", now, 6000); break;
			case BtErr::Stopped: say("Canceled", now, 2600); break;
			}
		}
	}

	bool Sound::tick(int64_t now)
	{
		if (!usable()) return false;
		tickBlue(now);
		std::string n = out.network();
		if (n != net)
		{
			net = n;
			forgetAt = 0;
			if (!net.empty() && net != home) arrived(now);
		}
		CastErr e = out.trouble();
		if (e != CastErr::None && on)
		{
			say((onBlue() ? "Playing on " + bt.audioName : std::string("Playing here")) + ": " + chosen.name + (e == CastErr::Code ? " wants a code" : " is not answering"), now, 6000);
			// While it is looked for, it may still turn up at a new address
			if (e == CastErr::Lost && now < seekUntil) lost = true; else giveUp(now);
		}
		if (lost && now >= seekUntil) giveUp(now);
		if (forgetAt && now >= forgetAt) { forgetAt = 0; keep(); }
		bool want = pg == Page::Speakers || now < seekUntil;
		if (want != looking) { looking = want; lookSince = now; out.look(want); }
		bool l = looking && now - lookSince > LookPatience;
		if (l != late) { late = l; dirty = true; }
		if (!note.empty() && now >= noteUntil) { note.clear(); dirty = true; }

		std::vector<Receiver> v;
		if (out.poll(v))
		{
			dirty = true;
			// The cursor stays on the same speaker when another one appears above it. At first it goes to the chosen one
			std::string at = cur < (int)found.size() && pg == Page::Speakers ? found[cur].id : on ? chosen.id : "";
			found = std::move(v);
			if (pg == Page::Speakers)
			{
				cur = std::max(0, std::min(cur, (int)found.size() - 1));
				for (size_t i = 0; i < found.size(); i++) if (found[i].id == at) cur = (int)i;
				if (!dragging) follow();
			}
			for (auto& r : found) if (on && r.id == chosen.id)
			{
				seekUntil = 0;
				if (r == chosen) continue;
				bool moved = r.host != chosen.host || r.port != chosen.port;		// nobody answers at the old address
				chosen = r;
				if (moved) lost = false;
				if (moved || !lost) out.choose(&chosen, moved);
				if (moved && onMove) onMove();
				keep();
			}
		}
		bool d = dirty;
		dirty = false;
		return d;
	}
}
