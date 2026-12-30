// The Lot Radio on two screens: opens them, runs the loop, and can be driven by a script for tests.
#include "app/views.h"
#include "app/visual_show.h"
#include "core/accent.h"
#include "platform/platform.h"
#include "player/bluetooth.h"
#include "player/outputs.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include <utility>
#include <unistd.h>

using namespace ba;

namespace
{
	struct Options
	{
		int w = 0, h = 0;
		std::string script, shots = ".";
	};

	// For tests: "A,hold:Down:1200,wait:500,tap:320:200,drag:200:380:200:200,shot:name,state,home,suspend,media:1". Taps are on the 640x480 grid
	struct Script
	{
		std::vector<std::string> steps;
		size_t at = 0;
		int64_t next = 0;
		std::string shot;
		bool active() const { return !steps.empty(); }
	};

	bool pushButton(const std::string& n, bool down)
	{
		if (n == "L2" || n == "R2")
		{
			SDL_Event e{};
			e.type = SDL_CONTROLLERAXISMOTION;
			e.caxis.axis = n == "L2" ? SDL_CONTROLLER_AXIS_TRIGGERLEFT : SDL_CONTROLLER_AXIS_TRIGGERRIGHT;
			e.caxis.value = down ? 32767 : 0;
			SDL_PushEvent(&e);
			return true;
		}
		static const std::pair<const char*, int> pad[] = {
			{"A", SDL_CONTROLLER_BUTTON_B}, {"B", SDL_CONTROLLER_BUTTON_A}, {"X", SDL_CONTROLLER_BUTTON_X}, {"Y", SDL_CONTROLLER_BUTTON_Y},
			{"L", SDL_CONTROLLER_BUTTON_LEFTSHOULDER}, {"R", SDL_CONTROLLER_BUTTON_RIGHTSHOULDER}, {"Up", SDL_CONTROLLER_BUTTON_DPAD_UP},
			{"Down", SDL_CONTROLLER_BUTTON_DPAD_DOWN}, {"Left", SDL_CONTROLLER_BUTTON_DPAD_LEFT}, {"Right", SDL_CONTROLLER_BUTTON_DPAD_RIGHT},
			{"Start", SDL_CONTROLLER_BUTTON_START}, {"Select", SDL_CONTROLLER_BUTTON_BACK}};
		for (auto& p : pad)
			if (n == p.first)
			{
				SDL_Event e{};
				e.type = down ? SDL_CONTROLLERBUTTONDOWN : SDL_CONTROLLERBUTTONUP;
				e.cbutton.button = p.second;
				SDL_PushEvent(&e);
				return true;
			}
		return false;
	}

	void pushMouse(SDL_Window* w, Uint32 type, int x, int y)	// window pixels
	{
		SDL_Event e{};
		e.type = type;
		if (type == SDL_MOUSEMOTION) { e.motion.windowID = SDL_GetWindowID(w); e.motion.x = x; e.motion.y = y; }
		else { e.button.windowID = SDL_GetWindowID(w); e.button.button = SDL_BUTTON_LEFT; e.button.x = x; e.button.y = y; }
		SDL_PushEvent(&e);
	}

	const char* stateName(State s)
	{
		static const char* n[] = {"stopped", "connecting", "playing", "paused", "waiting", "failed", "ended"};
		return n[(int)s];
	}

	long cpuMs() { return (long)(clock() / (CLOCKS_PER_SEC / 1000)); }
}

int main(int argc, char** argv)
{
	Options opt;
	for (int i = 1; i < argc; i++)
	{
		std::string a = argv[i];
		auto next = [&] { return i + 1 < argc ? argv[++i] : ""; };
		if (a == "--dir") setenv("LOT_RADIO_HOME", next(), 1);
		else if (a == "--size") sscanf(next(), "%dx%d", &opt.w, &opt.h);
		else if (a == "--script") opt.script = next();
		else if (a == "--shots") opt.shots = next();
		else
		{
			puts("lot-radio [--dir FOLDER] [--size 640x480|1024x768] [--script STEPS] [--shots FOLDER]");
			return a == "--help" ? 0 : 2;
		}
	}
	setvbuf(stdout, nullptr, _IOLBF, 0);

	// SDL's offscreen driver still gives work to the GPU. On the handheld that belongs to BananaOS's screens
	const char* driver = getenv("SDL_VIDEODRIVER");
	if (!opt.script.empty() && driver && !SDL_strcasecmp(driver, "offscreen") && !access("/sys/module/panfrost", F_OK))
	{
		SDL_Log("Panfrost: drawing this test without the GPU");
		setenv("SDL_VIDEODRIVER", "dummy", 1);
		setenv("SDL_RENDER_DRIVER", "software", 1);
		setenv("SDL_FRAMEBUFFER_ACCELERATION", "0", 1);
	}

	Platform plat;
	if (!plat.open(opt.w, opt.h)) return 1;
	int rc = 0;
	{
		std::string assets = Platform::assetFolder(), data = Platform::dataFolder();
		mkdir(data.c_str(), 0755);
		Accent accent = readAccent(Platform::settingsFile());
		setAccent(accent.color, accent.ink);
		printf("accent #%06x\n", accent.color);
		Fonts fonts;
		if (!fonts.load(assets + "/fonts")) return 1;
		Canvas top(plat.top, fonts, plat.device()), bottom(plat.bottom, fonts, false);
		if (!top.ok() || !bottom.ok()) return 1;
		for (Canvas* c : {&top, &bottom})
		{
			if (!c->loadImage("modern", assets + "/images/modern.img", true)) return 1;
			c->setModern(true);
		}
		auto speaker = std::make_shared<Speaker>();
		std::unique_ptr<Player> player = makePlayer(findCaFile(), 720, speaker);
		Site site(findCaFile(), data, assets + "/index.json");
		const char* sender = getenv("LOT_RADIO_SENDER");
		std::unique_ptr<IOutputs> outputs = makeOutputs(speaker, sender && *sender ? sender : assets + "/../bin/cliairplay");
		std::unique_ptr<IBluetooth> blue = makeBluetooth(speaker);
		Sound sound(*outputs, data + "/sound.json", blue.get());
		Library library(data);
		VisualPage page;
		App app(*player, site, sound, library, page);
		Loading loading;
		VisualShow visuals(top, app, *player, speaker, assets + "/visuals", data);
		auto ticks = [] { return (int64_t)SDL_GetTicks64(); };

		Script script;
		for (size_t p = 0; p < opt.script.size();)
		{
			size_t e = std::min(opt.script.size(), opt.script.find(',', p));
			std::string s = opt.script.substr(p, e - p);
			int a, b, c, d;
			char n[16];
			if (sscanf(s.c_str(), "hold:%15[^:]:%d", n, &a) == 2)
			{
				script.steps.push_back(std::string("press:") + n);
				script.steps.push_back("wait:" + std::to_string(a));
				script.steps.push_back(std::string("release:") + n);
			}
			else if (sscanf(s.c_str(), "drag:%d:%d:%d:%d", &a, &b, &c, &d) == 4)
			{
				auto at = [](const char* k, int x, int y) { return std::string(k) + ":" + std::to_string(x) + ":" + std::to_string(y); };
				script.steps.push_back(at("down", a, b));
				for (int i = 1; i <= 8; i++) script.steps.push_back(at("move", a + (c - a) * i / 8, b + (d - b) * i / 8));
				script.steps.push_back(at("up", c, d));
			}
			else script.steps.push_back(s);
			p = e + 1;
		}

		app.start(ticks());
		script.next = ticks() + 200;
		unsigned drawnTop = 0, drawnBottom = 0;
		int64_t frames = 0, moves = 0, slow = 0, worst = 0;
		int minute = -1, battery = -2, gaps = 0;
		State lastState = State::Stopped;
		Btn held = Btn::None;
		int64_t repeatAt = 0;
		// KMSDRM drops the first pictures after the start and after sleep, so draw some more than needed
		int64_t redrawUntil = ticks() + (plat.device() ? 8000 : 0), redrawAt = 0;
		int waitMs = 0;
		std::vector<TouchEvent> touches;
		while (!app.quit && !Platform::terminated())
		{
			SDL_Event e;
			bool got = SDL_WaitEventTimeout(&e, std::max(1, waitMs)) != 0;
			int64_t now = ticks();
			for (; got; got = SDL_PollEvent(&e) != 0)
			{
				if (e.type == SDL_QUIT || (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_CLOSE)) { app.quit = true; continue; }
				if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_EXPOSED) drawnTop = drawnBottom = 0;
				bool down;
				Btn b = plat.button(e, down);
				if (b != Btn::None && down)
				{
					bool typing = !app.inPlayer && app.tab == Tab::Search && app.typing;		// B held while typing deletes on
					app.button(b, now);
					bool arrow = b == Btn::Up || b == Btn::Down || b == Btn::Left || b == Btn::Right;
					held = arrow || (typing && b == Btn::B) ? b : Btn::None;
					repeatAt = now + 380;
				}
				else if (b != Btn::None)
				{
					if (b == held) held = Btn::None;
					app.release(b, now);
				}
				TouchEvent t;
				if (plat.touch(e, t)) app.touch(t.type, t.x, t.y, now);
			}
			if (held != Btn::None && now >= repeatAt) { app.button(held, now, true); repeatAt = now + 90; }
			touches.clear();
			plat.pollTouch(touches);
			for (auto& t : touches) app.touch(t.type, t.x, t.y, now);
			if (int step = plat.volumeKey()) sound.volumeKey(step, now, plat.volumeLevel());
			if (MediaKey k = plat.mediaKey(!sound.bluetooth().audio.empty()); k != MediaKey::None) app.media(k, now);
			if (plat.homeKey()) { app.button(Btn::Home, now); held = Btn::None; }
			if (speaker->cameBack()) app.soundBack(now);
			if (plat.woke())
			{
				app.suspend(now);
				speaker->release();
				held = Btn::None;
				redrawUntil = now + 8000;
			}

			if (script.active() && now >= script.next)
			{
				if (script.at >= script.steps.size()) break;
				std::string s = script.steps[script.at++];
				script.next = now + 120;
				int a, b, w, h;
				SDL_GetWindowSize(plat.bottom, &w, &h);
				auto mouse = [&](Uint32 type) { pushMouse(plat.bottom, type, a * w / 640, b * h / 480); };
				if (sscanf(s.c_str(), "wait:%d", &a) == 1) script.next = now + a;
				// Straight to the app: on the handheld the mouse is not used
				else if (sscanf(s.c_str(), "tap:%d:%d", &a, &b) == 2) { app.touch(Touch::Down, a, b, now); app.touch(Touch::Up, a, b, now); }
				else if (sscanf(s.c_str(), "down:%d:%d", &a, &b) == 2) { mouse(SDL_MOUSEBUTTONDOWN); script.next = now + 16; }
				else if (sscanf(s.c_str(), "move:%d:%d", &a, &b) == 2) { mouse(SDL_MOUSEMOTION); script.next = now + 16; }
				else if (sscanf(s.c_str(), "up:%d:%d", &a, &b) == 2) mouse(SDL_MOUSEBUTTONUP);
				else if (s.rfind("press:", 0) == 0) { pushButton(s.substr(6), true); script.next = now; }
				else if (s.rfind("release:", 0) == 0) pushButton(s.substr(8), false);
				else if (s.rfind("shot:", 0) == 0) script.shot = s.substr(5);
				else if (s == "home") app.button(Btn::Home, now);
				else if (s == "suspend") app.suspend(now);
				else if (s.rfind("load:", 0) == 0) setenv("LOT_RADIO_TEST_LOAD", s.substr(5).c_str(), 1);		// before the visuals begin, see Visualizer::work
				else if (sscanf(s.c_str(), "media:%d", &a) == 1) app.media((MediaKey)a, now);		// 1 play, 2 pause, 3 next, 4 previous
				else if (s == "state")
				{
					const Picture* p = player->picture();
					const SetList* l = std::as_const(app).setList();
					const NameList& n = std::as_const(app).nameList();
					printf("%lld state %s live=%d tab=%d ask=%d inPlayer=%d cursor=%d sets=%d/%d pos=%.1f len=%.1f title=\"%s\" track=%d pic=%dx%d frames=%lld slow=%lld worst=%lld cpu=%ld slots=%d query=\"%s\" typing=%d scope=%d hits=%d/%d/%d visuals=%d full=%d shown=%d sound-only=%d moves=%lld loading=%d err=%s\n", (long long)now, stateName(app.state), app.isLive, (int)app.tab, app.askQuit, app.inPlayer, l ? l->cursor : n.cursor, l ? (int)l->sets.size() : (int)n.names.size(), l ? l->total : n.total,
						app.position(), app.length(), app.nowTitle(time(nullptr)).c_str(), app.isLive ? -1 : app.trackAt(app.position()), p ? p->w : 0, p ? p->h : 0, (long long)frames, (long long)slow, (long long)worst, cpuMs(), (int)app.live.slots.size(), app.query.c_str(), app.typing, app.scope, app.found.total, app.hits[0].total, app.hits[1].total, app.visuals, app.visualFull, visuals.showing(), player->soundOnly(), (long long)moves, loading.on(), errText(app.playErr));
					printf("  picks=%d mine=%d menu=%d/%d clear=%d gone=%d picked=%d recent=%d/%d stars=%d/%d/%d waiting=\"%s\"\n", l ? l->picks : app.tab == Tab::Shows && app.showPicks, app.mine, app.menu, app.menuCursor, app.askClear, app.gone(l ? l->cursor : n.cursor), app.picked[3], app.mineSets[0].total, (int)library.recent.size(), app.mineSets[1].total, app.mineNames[0].total, app.mineNames[1].total, app.waiting() ? app.waiting()->set.title.c_str() : "");
					if (sound.usable()) printf("  sound page=%d out=\"%s\" chosen=\"%s\" casting=%d waiting=%d volume=%d speakers=%d blue=%d lag=%.3f net=\"%s\" note=\"%s\" text=\"%s\"\n", (int)sound.page(), sound.name().c_str(), sound.airplay() ? sound.speaker().name.c_str() : "", outputs->casting(), player->waiting(), sound.volume(), (int)sound.receivers().size(), (int)sound.bluetooth().devices.size(), speaker->lag(), sound.network().c_str(), sound.notice().c_str(), app.stateText().c_str());
					const Plan& plan = page.plan;
					const Pick on = plan.now().value_or(Pick{});
					printf("  visuals page=%d engine=%s now=%s/%d \"%s\" place=\"%s\" coming=%s locked=%d limit=%d plays=\"%s\" stars=%d levels=%d rows=%d hits=%d slow=%d drawing: %s\n", (int)page.page(), info(plan.engine()).id, info(on.engine).id, plan.now() ? on.number : -1, page.cat.name(on).c_str(), page.placeText().c_str(),
						plan.coming() ? info(*plan.coming()).id : "", plan.isLocked(), page.cat.limit, plan.words().c_str(), (int)plan.stars().size(), (int)page.levels.size(), page.levels.empty() ? 0 : (int)page.levels.back().rows.size(), page.hits, (int)page.cat.slow.size(), visuals.report().c_str());
					printf("  playing: %s\n", player->soundReport().c_str());
					worst = 0;
				}
				else if (pushButton(s, true)) pushButton(s, false);
				else { printf("unknown step: %s\n", s.c_str()); rc = 2; break; }
			}

			int frameWait = 100;
			bool fresh = player->pump(now, frameWait);
			app.tick(now);
			if (int g = player->gaps(); g != gaps) { gaps = g; printf("%lld.%03lld sound gap: %s; visuals: %s\n", (long long)(now / 1000), (long long)(now % 1000), player->soundReport().c_str(), visuals.report().c_str()); }
			if (app.state != lastState)
			{
				printf("%lld.%03lld %s%s at %.1f%s%s\n", (long long)(now / 1000), (long long)(now % 1000), stateName(app.state), app.isLive ? " live" : (" " + app.current.id).c_str(), app.position(),
					app.playErr != Err::None ? ": " : "", errText(app.playErr));
				lastState = app.state;
			}

			SysInfo sys = plat.info();
			bool sysNew = sys.minute != minute || sys.battery != battery;
			minute = sys.minute; battery = sys.battery;
			bool again = now < redrawUntil && now >= redrawAt;
			if (again) redrawAt = now + 250;
			bool shot = !script.shot.empty();
			bool moved = visuals.update(now);
			bool turning = loading.update(now, app.loading() && !visuals.showing());
			if (fresh || moved || turning || sysNew || again || shot || drawnTop != app.revision)
			{
				drawTop(top, app, *player, fresh, sys, visuals.plate(), loading);
				if (shot) top.capture(opt.shots + "/" + script.shot + "-top.bmp");
				top.end();
				visuals.presented();
				drawnTop = app.revision;
				if (fresh) frames++;
				if (moved) moves++;
			}
			if (again || shot || drawnBottom != app.revision)
			{
				drawBottom(bottom, app);
				if (shot) bottom.capture(opt.shots + "/" + script.shot + "-bottom.bmp");
				bottom.end();
				drawnBottom = app.revision;
			}
			script.shot.clear();
			int64_t took = ticks() - now;
			if (took > 50) slow++;
			worst = std::max(worst, took);
			waitMs = std::min(app.state == State::Playing ? frameWait : 16, plat.device() ? 12 : 16);
		}
		app.finish();
		visuals.save();
		site.close();
		player->close();
		player.reset();
		speaker->close();		// a connection that cannot be interrupted may still hold it
	}
	plat.close();
	fflush(stdout);
	_exit(rc);		// do not wait for a thread that is stuck in a name lookup
}
