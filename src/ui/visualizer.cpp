#include "visualizer.h"
#include "core/priority.h"
#include "synths/gl_kit.h"
#include "synths/light_synth.h"
#include <EGL/egl.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <projectM-4/projectM.h>

namespace ba
{
	using Clock = std::chrono::steady_clock;
	static double since(Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); }

	namespace
	{
		// Without sound for a second, the visuals hear this instead: a slow, quiet tone, so that they don't stand still
		struct Murmur
		{
			double phase = 0;
			void tone(std::vector<int16_t>& out, double seconds)
			{
				const int n = int(seconds * 48000);
				out.resize(size_t(n) * 2);
				for (int i = 0; i < n; i++, phase += 1 / 48000.0)
				{
					const double w = 2 * M_PI * phase;
					const double v = 0.12 * (0.55 + 0.45 * std::sin(phase * 2.1)) * (std::sin(70 * w) + 0.5 * std::sin(331 * w) + 0.25 * std::sin((900 + 300 * std::sin(phase * 0.7)) * w));
					out[size_t(i) * 2] = out[size_t(i) * 2 + 1] = int16_t(std::clamp(v, -1.0, 1.0) * 32767);
				}
			}
		};

		// What one engine leaves behind must not disturb the next one
		void clean()
		{
			glBindVertexArray(0);
			glUseProgram(0);
			glBindBuffer(GL_ARRAY_BUFFER, 0);
			for (GLuint i = 0; i < 8; i++) glBindSampler(i, 0);
			for (GLenum c : {GL_BLEND, GL_DEPTH_TEST, GL_CULL_FACE, GL_SCISSOR_TEST, GL_STENCIL_TEST}) glDisable(c);
			glBlendEquation(GL_FUNC_ADD);
			glColorMask(1, 1, 1, 1);
			glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
			glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
			glActiveTexture(GL_TEXTURE0);
		}
	}

	// One engine at work. Belongs to the drawing thread
	struct Visualizer::Act
	{
		Engine engine;
		std::unique_ptr<LightSynth> synth;		// or
		projectm_handle milk = nullptr;
		bool failed = false;					// MilkDrop: this preset can't be shown
		int number = -1, level = 0, w = 0, h = 0;
		bool held = false, any = false;			// any: it has drawn something
		int pictures = 0, slow = 0;				// since the visual began
		double due = 0, dark = 0;
		Clock::time_point from;

		bool scales() const { return milk || engine == Engine::Vlm2 || engine == Engine::Neon; }		// drawn faster with fewer dots
		~Act()
		{
			if (milk) projectm_destroy(milk);
			if (synth) synth->end();
		}
	};

	Visualizer::Visualizer(SDL_Renderer* top, std::shared_ptr<Speaker> sp, const Pack& pack, const std::string& share, const std::string& own) : top(top), speaker(std::move(sp)), pack(pack), share(share), own(own)
	{
		SDL_RendererInfo info;
		if (SDL_GetRendererInfo(top, &info) || strcmp(info.name, "opengles2")) { SDL_Log("visualizer: off"); broken = true; }
	}

	bool Visualizer::start()
	{
		for (int i = 0; i < Buffers; i++)
		{
			tex[i] = SDL_CreateTexture(top, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, W, H);
			if (!tex[i] || SDL_GL_BindTexture(tex[i], nullptr, nullptr)) { SDL_Log("visualizer: %s", SDL_GetError()); return false; }
			GLint t = 0;
			glGetIntegerv(GL_TEXTURE_BINDING_2D, &t);
			id[i] = t;
			SDL_GL_UnbindTexture(tex[i]);
			SDL_SetTextureScaleMode(tex[i], SDL_ScaleModeLinear);
			SDL_SetTextureBlendMode(tex[i], SDL_BLENDMODE_NONE);
		}
		glFinish();

		// SDL's context is current after the calls above. The worker gets one of the same kind that shares its textures
		EGLDisplay dpy = eglGetCurrentDisplay();
		EGLContext mother = eglGetCurrentContext();
		EGLint cfgId = 0, n = 0;
		EGLConfig cfg = nullptr;
		if (dpy == EGL_NO_DISPLAY || mother == EGL_NO_CONTEXT || !eglQueryContext(dpy, mother, EGL_CONFIG_ID, &cfgId)) { SDL_Log("visualizer: no EGL context"); return false; }
		const EGLint byId[] = {EGL_CONFIG_ID, cfgId, EGL_NONE}, version[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
		if (!eglChooseConfig(dpy, byId, &cfg, 1, &n) || n < 1) { SDL_Log("visualizer: no EGL config"); return false; }
		EGLContext mine = eglCreateContext(dpy, cfg, mother, version);
		if (mine == EGL_NO_CONTEXT) { SDL_Log("visualizer: no OpenGL ES 3 context (%x)", eglGetError()); return false; }
		display = dpy;
		context = mine;
		thread = std::thread([this] { work(); });
		return true;
	}

	Visualizer::~Visualizer()
	{
		release();
	}

	void Visualizer::release()
	{
		if (!thread.joinable() && !tex[0]) return;
		{ std::lock_guard<std::mutex> l(m); quit = true; }
		quitting = true;
		cv.notify_all();
		if (thread.joinable()) thread.join();
		quitting = false;
		for (auto& t : loaders) t.join();
		loaders.clear();
		made.clear();
		if (on) speaker->ear.listen(false);
		if (context) eglDestroyContext(display, context);
		context = display = nullptr;
		for (SDL_Texture*& t : tex) if (t) { SDL_DestroyTexture(t); t = nullptr; }
		ready = shown = -1;
		on = quit = isNew = false;
		want = Order();
		asked.clear();
		dropped.clear();
		SDL_Log("visualizer: released");
	}

	void Visualizer::presented()
	{
		// The panel's reads of the old picture may still be under way, and the worker reuses it as soon as picture() takes another
		glFinish();
	}

	void Visualizer::run(bool wanted, bool full)
	{
		if (!ok()) return;
		if (!thread.joinable() && (!wanted || !start()))
		{
			if (wanted) { broken = true; release(); }
			return;
		}
		std::lock_guard<std::mutex> l(m);
		whole = full;
		if (on == wanted) return;
		on = wanted;
		speaker->ear.listen(wanted);
		cv.notify_all();
	}

	void Visualizer::order(const Order& o) { std::lock_guard<std::mutex> l(m); want = o; }
	void Visualizer::prepare(Engine e) { std::lock_guard<std::mutex> l(m); asked.push_back(e); }
	void Visualizer::forget(Engine e) { std::lock_guard<std::mutex> l(m); dropped.push_back(e); }
	std::vector<Visualizer::News> Visualizer::news() { std::lock_guard<std::mutex> l(m); return std::exchange(told, {}); }

	std::string Visualizer::report()
	{
		std::lock_guard<std::mutex> l(m);
		char t[160] = "";
		if (pictures) snprintf(t, sizeof t, "%d pictures, %.1f ms each, worst %.0f, %d late, %.1f beside", pictures, busy / pictures, worst, late, beside);
		pictures = late = 0;
		busy = worst = 0;
		return t;
	}

	bool Visualizer::fresh()
	{
		std::lock_guard<std::mutex> l(m);
		bool r = isNew && on;
		isNew = false;
		return r;
	}

	SDL_Texture* Visualizer::picture(SDL_Rect& part)
	{
		std::lock_guard<std::mutex> l(m);
		if (ready >= 0) { shown = ready; ready = -1; }
		if (shown < 0) return nullptr;
		part = size[shown];
		return tex[shown];
	}

	void Visualizer::work()
	{
		rank(Rank::Visuals);		// a late picture is better than a gap in the sound. The engines' own threads start from here and get the same
		std::vector<std::thread> crowd;
		if (const char* e = getenv("LOT_RADIO_TEST_LOAD"))		// for tests: the visuals want far more than there is
			for (int i = atoi(e); i > 0; i--) crowd.emplace_back([this] { for (volatile unsigned n = 0; !quitting; n = n + 1) {} });
		struct Rest { std::vector<std::thread>& t; ~Rest() { for (auto& x : t) x.join(); } } rest{crowd};
		if (!eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context)) { SDL_Log("visualizer: context (%x)", eglGetError()); broken = true; return; }
		GLuint fbo[Buffers] = {};
		gl::Blit blit;
		gl::Target aside;			// for a picture with fewer dots, or one that appears over another
		std::string why;
		glGenFramebuffers(Buffers, fbo);
		bool complete = blit.start(why);
		for (int i = 0; i < Buffers; i++)
		{
			glBindFramebuffer(GL_FRAMEBUFFER, fbo[i]);
			glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, id[i], 0);
			if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) complete = false;
		}
		if (!complete) { SDL_Log("visualizer: %s", why.c_str()); broken = true; }
		else SDL_Log("visualizer: %s, %s", glGetString(GL_RENDERER), glGetString(GL_VERSION));

		std::map<Engine, std::unique_ptr<Act>> acts;
		std::map<Engine, unsigned> loading;		// with the round it began in: what forget() was called for meanwhile is thrown away
		std::vector<Engine> gone;				// they don't start here
		unsigned rounds = 0, seenTurn = 0;
		Act *now = nullptr, *next = nullptr;	// next: draws unseen until it has pictures, then it appears over the other one, which goes on
		double shows = 0;						// how much of next can be seen
		Clock::time_point due = Clock::now(), last = due, came;
		std::vector<int16_t> pcm;
		std::vector<float> sound;
		double silent = 0;
		Murmur murmur;
		bool hush = false;

		auto load = [&](Engine e) {
			if (acts.count(e) || loading.count(e)) return;
			if (std::find(gone.begin(), gone.end(), e) != gone.end()) { tell({News::Lost, e, 0}); return; }
			if (e == Engine::MilkDrop)
			{
				auto a = std::make_unique<Act>();
				a->engine = e;
				a->milk = pack.size() ? projectm_create() : nullptr;
				if (!a->milk) { SDL_Log("visualizer: projectM could not start"); gone.push_back(e); tell({News::Lost, e, 0}); return; }
				projectm_set_mesh_size(a->milk, 32, 24);
				projectm_set_fps(a->milk, Fps);
				projectm_set_soft_cut_duration(a->milk, 1.5);
				projectm_set_preset_locked(a->milk, true);		// the plan decides when to change
				projectm_set_preset_switch_failed_event_callback(a->milk, [](const char*, const char*, void* f) { *(bool*)f = true; }, &a->failed);
				acts[e] = std::move(a);
				tell({News::Ready, e, 0});
				return;
			}
			loading[e] = ++rounds;
			std::lock_guard<std::mutex> l(m);
			loaders.emplace_back([this, e, r = rounds] {
				rank(Rank::Visuals);
				auto t = Clock::now();
				std::string bad;
				auto s = makeSynth(e, share, own, bad);
				if (s) SDL_Log("visualizer: %s got ready in %.0f ms", info(e).id, since(t) * 1000);
				else SDL_Log("visualizer: %s: %s", info(e).id, bad.c_str());
				std::lock_guard<std::mutex> l(m);
				made.push_back({e, std::move(s), r});
			});
		};
		auto drop = [&](Engine e) {
			if (now && now->engine == e) now = nullptr;
			if (next && next->engine == e) next = nullptr;
			clean();
			acts.erase(e);
			clean();
		};
		auto show = [&](Act& a, const Order& o, bool smooth) {
			a.number = o.pick.number;
			a.level = a.scales() ? o.level : 0;
			a.from = Clock::now();
			a.pictures = a.slow = 0;
			a.dark = 0;
			a.failed = false;
			clean();
			if (a.milk)
			{
				const std::string text = pack.text(a.number);
				if (text.empty()) a.failed = true;
				else projectm_load_preset_data(a.milk, text.c_str(), smooth);
			}
			else a.synth->select(a.number);
		};

		while (!broken)
		{
			Order o;
			std::vector<Engine> ask, forgotten;
			std::vector<Made> came2;
			bool full;
			{
				std::unique_lock<std::mutex> l(m);
				if (!on && !quit)
				{
					cv.wait(l, [&] { return on || quit; });
					due = last = Clock::now();
				}
				if (quit) break;
				o = want;
				full = whole;
				ask.swap(asked);
				forgotten.swap(dropped);
				came2.swap(made);
			}
			for (Engine e : forgotten) { drop(e); loading.erase(e); gone.erase(std::remove(gone.begin(), gone.end(), e), gone.end()); }
			for (Made& x : came2)
			{
				auto l = loading.find(x.engine);
				if (l == loading.end() || l->second != x.round) continue;
				loading.erase(l);
				clean();
				if (x.synth && !x.synth->begin(why)) { SDL_Log("visualizer: %s: %s", info(x.engine).id, why.c_str()); x.synth->end(); x.synth.reset(); }
				if (!x.synth) { gone.push_back(x.engine); tell({News::Lost, x.engine, 0}); continue; }
				auto a = std::make_unique<Act>();
				a->engine = x.engine;
				a->synth = std::move(x.synth);
				acts[x.engine] = std::move(a);
				tell({News::Ready, x.engine, 0});
			}
			for (Engine e : ask) load(e);
			if (o.turn && !acts.count(o.pick.engine)) load(o.pick.engine);

			// Another visual
			auto here = acts.find(o.pick.engine);
			if (o.turn && o.turn != seenTurn && here != acts.end())
			{
				seenTurn = o.turn;
				Act* a = here->second.get();
				const bool smooth = a == now && !next && a->any && since(a->from) >= Seconds;		// MilkDrop fades by itself when nobody pressed a button
				a->held = !o.held;		// so that it is told below
				show(*a, o, smooth);
				if (a == now) next = nullptr;		// back before the other one could be seen
				else if (!now || !now->any) { now = a; next = nullptr; }
				else if (a != next) { next = a; shows = 0; came = Clock::now(); a->due = 0; }
				hush = false;
			}
			Act* lead = next ? next : now;
			if (lead && lead->engine == o.pick.engine)
			{
				if (lead->held != o.held)
				{
					lead->held = o.held;
					if (lead->synth) lead->synth->hold(o.held);
					if (!o.held && !lead->pictures) lead->from = Clock::now();
					if (!o.held) lead->from = Clock::now();
				}
				if (lead->scales() && lead->level != o.level) { lead->level = o.level; lead->pictures = lead->slow = 0; }
			}

			// Everybody hears the same
			const auto start = Clock::now();
			const double passed = std::min(0.1, std::chrono::duration<double>(start - last).count());
			last = start;
			speaker->ear.heard(pcm);
			silent = pcm.empty() ? silent + passed : 0;
			if (silent > 1) murmur.tone(pcm, passed);
			sound.resize(pcm.size());
			for (size_t i = 0; i < pcm.size(); i++) sound[i] = pcm[i] / 32768.f;

			if (now)
			{
				int b = 0;
				{
					std::lock_guard<std::mutex> l(m);
					while (b == ready || b == shown) b++;
					size[b] = full ? SDL_Rect{0, 0, FullW, FullH} : SDL_Rect{0, 0, WideW, WideH};
				}
				const int w = size[b].w, h = size[b].h;
				const double aspect = (double)w / h;
				if (next && !shows && (next->pictures >= 15 || since(came) > 3) && next->any) shows = 0.001;
				if (next && shows > 0) shows += passed / 0.7;
				if (next && shows >= 1) { now = next; next = nullptr; }

				bool drawn = false;
				Engine lost = Engine::All;
				for (Act* a : {now, next})
				{
					if (!a) continue;
					const float alpha = a == next ? (float)std::min(shows, 1.0) : 1;
					const int cut = a->level == 2 ? 2 : 4, aw = a->level ? w * cut / (a->level == 2 ? 4 : 5) / 2 * 2 : w, ah = a->level ? h * cut / (a->level == 2 ? 4 : 5) / 2 * 2 : h;	// 4/5, 1/2
					clean();
					if (a->milk)
					{
						if (a->failed) continue;
						if (!pcm.empty()) projectm_pcm_add_int16(a->milk, pcm.data(), (unsigned)std::min<size_t>(pcm.size() / 2, 2048), PROJECTM_STEREO);
						if (aw != a->w || ah != a->h) { projectm_set_window_size(a->milk, a->w = aw, a->h = ah); a->pictures = 0; }
						const bool straight = aw == w && a == now;
						if (!straight && !aside.make(aw, ah, GL_RGBA8)) continue;
						projectm_opengl_render_frame_fbo(a->milk, straight ? fbo[b] : aside.fbo);
						clean();
						if (!straight && (a == now || shows > 0)) blit.draw(aside.tex, aw, -ah, aspect, false, false, fbo[b], w, h, aspect, alpha);
						a->any = drawn = true;
						a->pictures++;
						continue;
					}
					if (aw != a->w || ah != a->h) { a->synth->size(a->w = aw, a->h = ah, aspect); a->pictures = 0; }
					a->due = std::min(a->due + passed * 60, 4.0);		// the synths go in sixtieths of a second
					const int steps = (int)(a->due + 0.05);
					a->due -= steps;
					const size_t n = sound.size() / 2;
					bool made1 = false;
					if (!steps) a->synth->hear(sound.data(), (int)n);
					for (int i = 0; i < steps; i++)
					{
						const size_t p = n * i / steps, q = n * (i + 1) / steps;
						a->synth->hear(sound.data() + p * 2, int(q - p));
						made1 |= a->synth->step(i == steps - 1);
					}
					if (made1) { a->any = true; a->pictures++; }
					clean();
					if (a == now || shows > 0) a->synth->draw(fbo[b], w, h, aspect, alpha);
					drawn = drawn || a->any;
					a->dark = a->synth->black() ? a->dark + passed : 0;		// some effects need loud music, and a black screen looks switched off
					if (a->synth->failed()) lost = a->engine;
				}
				clean();
				glFinish();						// the main thread may draw it as soon as it is handed over
				const double took = since(start) * 1000;
				{
					std::lock_guard<std::mutex> l(m);
					if (drawn) { ready = b; isNew = true; }
					pictures++;
					busy += took;
					worst = std::max(worst, took);
					late += took > 1000.0 / Fps;
					beside = lead && lead->synth ? lead->synth->beside() : 0;
				}
				if (lost != Engine::All) { SDL_Log("visualizer: %s stopped", info(lost).id); drop(lost); gone.push_back(lost); tell({News::Lost, lost, seenTurn}); continue; }

				// When it has to go. Told once for each visual
				lead = next ? next : now;
				if (!hush && o.turn == seenTurn && lead->engine == o.pick.engine)
				{
					const bool alone = !next;
					if (alone && lead->pictures > 10 && took > 45) lead->slow++;		// the first pictures include compiling the shaders
					if (lead->failed) { hush = true; tell({News::Leaves, lead->engine, seenTurn}); }
					else if (lead->scales() && lead->slow > Fps) { hush = lead->level >= 2; lead->slow = 0; tell({News::Slow, lead->engine, seenTurn}); }
					else if (!lead->held && alone && lead->dark > 1) { hush = true; tell({News::Leaves, lead->engine, seenTurn}); }
					else if (!lead->held && since(lead->from) > Seconds) { hush = true; tell({News::Over, lead->engine, seenTurn}); }
				}
			}
			if (o.held) hush = false;

			due = std::max(due + std::chrono::microseconds(1000000 / Fps), Clock::now());
			std::unique_lock<std::mutex> l(m);
			cv.wait_until(l, due, [&] { return quit; });
		}
		clean();
		acts.clear();
		blit.drop();
		aside.drop();
		glDeleteFramebuffers(Buffers, fbo);
		eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
	}
}
