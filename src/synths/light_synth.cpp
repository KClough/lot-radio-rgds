#include "light_synth.h"
#include "gl_kit.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <thread>

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "neon/stb_image.h"
#pragma GCC diagnostic pop

#include "neon/neon_gles.h"
#include "old/old_look.h"
#include "old/old_show.h"
#include "st/st_show.h"
#include "vlm/vlm_cart.h"
#include "vlm/vlm_engine.h"
#include "vlm/vlm_fx.h"
#include "vlm2/miniz.h"
#include "vlm2/vlm2_engine.h"

namespace ba
{
	namespace
	{
		using Bytes = std::vector<uint8_t>;
		int16_t whole(float v) { return int16_t(std::clamp(v, -1.f, 1.f) * 32767.f); }
		void put(Bytes& o, uint32_t v) { for (int i = 0; i < 4; i++) o.push_back(uint8_t(v >> (8 * i))); }
		uint32_t get(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

		bool readFile(const std::string& path, Bytes& out, size_t most = 200u << 20)
		{
			std::ifstream f(path, std::ios::binary | std::ios::ate);
			if (!f) return false;
			std::streamoff n = f.tellg();
			if (n <= 0 || (size_t)n > most) return false;
			out.resize((size_t)n);
			f.seekg(0);
			return (bool)f.read((char*)out.data(), n);
		}

		// The kept part of a file: a mark, the plain size, the packed bytes. As in the Apple TV app
		const char *const Mark2 = "LOTVLM2A", *const MarkNeon = "LOTNEON1";
		Bytes pack(const char* mark, const Bytes& o)
		{
			mz_ulong n = mz_compressBound((mz_ulong)o.size());
			Bytes z(n), d(mark, mark + 8);
			if (mz_compress2(z.data(), &n, o.data(), (mz_ulong)o.size(), 9) != MZ_OK) return {};
			put(d, (uint32_t)o.size());
			d.insert(d.end(), z.begin(), z.begin() + n);
			return d;
		}
		Bytes unpack(const char* mark, const Bytes& kept)		// empty when it is damaged
		{
			if (kept.size() < 16 || memcmp(kept.data(), mark, 8) || get(&kept[8]) > (4u << 20)) return {};
			mz_ulong n = get(&kept[8]);
			Bytes o(n);
			return mz_uncompress(o.data(), &n, &kept[12], (mz_ulong)(kept.size() - 12)) == MZ_OK && n == o.size() ? o : Bytes();
		}

		bool jpeg(const uint8_t* data, size_t size, Bytes& px, int& w, int& h)
		{
			int n = 0;
			stbi_uc* p = stbi_load_from_memory(data, (int)size, &w, &h, &n, 4);
			if (!p) return false;
			px.assign(p, p + (size_t)w * h * 4);
			stbi_image_free(p);
			return true;
		}

		// Both VLMs were made for records. The station's sound is about 10 dB quieter, and many effects then stay almost black: here it is brought to the
		// loudness of a record, slowly, so that quiet passages stay quieter than loud ones. Silence is left alone. Only the engines hear this.
		struct Loudness
		{
			double power = 0.01;
			float gain = 1;
			std::vector<float> out;
			const float* make(const float* s, int n)
			{
				double p = 0;
				for (int i = 0; i < n * 2; i++) p += double(s[i]) * s[i];
				p /= std::max(1, n * 2);
				if (p > 1e-5) power += (p - power) * (1 - std::exp(-(n / 48000.0) / (p > power ? 1.5 : 6)));
				const float want = float(std::clamp(0.2 / std::sqrt(power), 1.0, 6.0)), step = n ? (want - gain) / n : 0;
				out.resize(size_t(n) * 2);
				for (int i = 0; i < n; i++)
				{
					gain += step;
					for (int c = 0; c < 2; c++)
					{
						const float x = s[i * 2 + c] * gain, a = std::fabs(x);
						out[size_t(i * 2 + c)] = a < 0.8f ? x : std::copysign(0.8f + 0.2f * std::tanh((a - 0.8f) / 0.2f), x);
					}
				}
				return out.data();
			}
		};

		std::vector<int> upTo(int n) { std::vector<int> a(n); for (int i = 0; i < n; i++) a[i] = i; return a; }

		// Less than one and a half of 255 on average, in every seventh pixel
		bool dark(const uint32_t* p, size_t n)
		{
			uint64_t sum = 0, many = 0;
			for (size_t i = 0; i < n; i += 7, many++) sum += (p[i] & 255) + (p[i] >> 8 & 255) + (p[i] >> 16 & 255);
			return sum * 2 < many * 9;
		}

		// The flashing() lists are the effects that went over the limit of WCAG 2.3.1 (more than three flashes in one second over a quarter of the
		// picture) with one of two sounds: a hard beat, and the station's own. Measured for the Apple TV app on 2026-12-29; other music can make others flash too

		class Vlm : public LightSynth		// the Atari Jaguar CD's
		{
		public:
			bool load(const Bytes& jag, std::string& why)
			{
				vlm_cart::Info i;
				return !vlm_cart::Build(jag, &i, &why).empty() && e.Start(i.core, 0, 1, &why);
			}
			int count() const override { return vlm_fx::kBanks * vlm_fx::kEffects; }
			std::string name(int i) const override { return vlm_fx::Name(at(i)); }
			std::vector<int> chosen() const override		// not the nearly black ones, not those with the Jaguar's logo, which stands still
			{
				std::vector<int> a;
				for (int i = 0; i < vlm_fx::kChanceBanks * vlm_fx::kEffects; i++) if (!vlm_fx::Dark(at(i))) a.push_back(i);
				return a;
			}
			std::vector<int> flashing() const override { return {20, 21, 22, 24, 25, 26, 28, 31}; }
			bool begin(std::string& why) override { return blit.start(why); }
			void end() override { blit.drop(); if (tex) glDeleteTextures(1, &tex); tex = 0; }
			void size(int, int, double aspect) override		// a pixel of the Jaguar's is a little narrower than high
			{
				const double pixel = (4.0 / 3) * 240 / 326;
				const int side = std::clamp((int(aspect * 240 / pixel + 0.5) - 326 + 1) / 2, 0, vlm_engine::Engine::kMaxSide);
				if (side != e.Side()) e.SetWide(side);
			}
			void select(int i) override { e.Select(at(i).bank, at(i).effect); }
			void hear(const float* quiet, int n) override	// the Jaguar's CD: 44.1 kHz, 16 bits
			{
				const float* s = loud.make(quiet, n);
				out.clear();
				for (int i = 0; i < n; i++)
				{
					const float l = s[i * 2], r = s[i * 2 + 1];
					for (; place < 1; place += 48000.0 / 44100) { out.push_back(whole(left + (l - left) * float(place))); out.push_back(whole(right + (r - right) * float(place))); }
					place -= 1; left = l; right = r;
				}
				e.Push(out.data(), out.size() / 2);
			}
			bool step(bool wanted) override
			{
				std::string why;
				e.seen = wanted;
				e.Frame(&why);
				if (!wanted) return false;
				if (!tex || w != e.Width()) { if (tex) glDeleteTextures(1, &tex); tex = gl::texture(w = e.Width(), Lines, GL_RGBA8, GL_LINEAR); }
				glActiveTexture(GL_TEXTURE0);
				glBindTexture(GL_TEXTURE_2D, tex);
				glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
				glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, Lines, GL_RGBA, GL_UNSIGNED_BYTE, e.Picture().data());
				isBlack = dark(e.Picture().data(), size_t(w) * Lines);
				return true;
			}
			void draw(unsigned fbo, int ow, int oh, double aspect, float alpha) override { if (tex) blit.draw(tex, w, Lines, aspect, true, true, fbo, ow, oh, aspect, alpha); }
			bool black() const override { return isBlack; }
		private:
			static constexpr int Lines = 238;		// the last two are always black
			static vlm_fx::Choice at(int i) { return {i / vlm_fx::kEffects, i % vlm_fx::kEffects + 1}; }
			vlm_engine::Engine e;
			gl::Blit blit;
			GLuint tex = 0;
			int w = 0;
			bool isBlack = false;
			Loudness loud;
			double place = 0;		// between 48 and 44.1 kHz: the place, and the last pair
			float left = 0, right = 0;
			std::vector<int16_t> out;
		};

		class Vlm2 : public LightSynth		// the Nuon's
		{
		public:
			bool load(const Bytes& kept, std::string& why)
			{
				const Bytes o = unpack(Mark2, kept);
				why = "the kept part of the firmware is damaged";
				if (o.size() < 8) return false;
				const uint32_t bank = get(o.data());
				if (uint64_t(bank) + 8 > o.size() || uint64_t(bank) + 8 + get(&o[4 + bank]) > o.size()) return false;
				vlm2::Firmware fw;
				fw.bank.assign(o.begin() + 4, o.begin() + 4 + bank);
				fw.bands.assign(o.begin() + 8 + bank, o.begin() + 8 + bank + get(&o[4 + bank]));
				return e.Load(fw, why);
			}
			int count() const override { return e.EffectCount(); }
			std::string name(int i) const override { return "Effect " + std::to_string(i); }
			std::vector<int> chosen() const override { return upTo(count()); }
			std::vector<int> flashing() const override { return {139}; }
			bool begin(std::string& why) override
			{
				if (!blit.start(why)) return false;
				hd = std::make_unique<vlm2::HdRenderer>();
				if (!hd->UseGpu(nullptr)) { why = vlm2::HdGpuError(); return false; }		// the processor would be too slow for its full size here
				e.SetHd(hd.get(), 3);		// 60 pictures a second: two between the Nuon's 20
				return true;
			}
			void end() override { e.SetHd(nullptr); hd.reset(); blit.drop(); }
			void size(int w, int h, double a) override
			{
				const double much = std::sqrt(double(w) * h / (640 * 480));		// more dots than that are too slow for a few effects on a handheld
				if (much > 1) { w = int(w / much) / 2 * 2; h = int(h / much) / 2 * 2; }
				if (w != hd->Width() || h != hd->Height()) hd->Configure(w, h, a);
				shape = a;
			}
			void select(int i) override { e.SetEffect(i); }
			void hear(const float* quiet, int n) override
			{
				const float* s = loud.make(quiet, n);
				out.resize(size_t(n) * 2);
				for (size_t i = 0; i < out.size(); i++) out[i] = whole(s[i]);
				e.Push(out.data(), size_t(n));
			}
			bool step(bool wanted) override
			{
				e.only_frames = !wanted;
				hd->Into(nullptr, wanted);
				e.Field();
				return wanted;
			}
			void draw(unsigned fbo, int w, int h, double aspect, float alpha) override { if (auto t = GLuint(uintptr_t(hd->GpuPicture()))) blit.draw(t, hd->Width(), hd->Height(), shape, false, false, fbo, w, h, aspect, alpha); }
		private:
			vlm2::Engine e;
			std::unique_ptr<vlm2::HdRenderer> hd;
			gl::Blit blit;
			double shape = 16.0 / 9;
			Loudness loud;
			std::vector<int16_t> out;
		};

		class Neon : public LightSynth		// the Xbox 360's. Its code runs on a thread of its own, up to two steps ahead: as many as a picture takes
		{
		public:
			~Neon() override
			{
				{ std::lock_guard<std::mutex> l(m); quit = true; }
				cv.notify_all();
				if (thread.joinable()) thread.join();
			}
			bool load(const Bytes& kept, std::string& why)
			{
				const Bytes o = unpack(MarkNeon, kept);
				if (o.empty()) { why = "the kept part of the dashboard is damaged"; return false; }
				try
				{
					p = std::make_unique<neon::Player>(o, jpeg);
					const float quiet[20] = {};
					p->Next(quiet, next[0]);		// it knows its presets only after the first picture
				}
				catch (const std::exception& x) { why = x.what(); return false; }
				ready = 1;
				thread = std::thread([this] { work(); });
				return true;
			}
			int count() const override { return p->Count(); }
			std::string name(int i) const override { return "Preset " + std::to_string(i + 1); }
			std::vector<int> chosen() const override { return upTo(count()); }
			std::vector<int> flashing() const override { return {1, 2, 3, 4, 12, 13, 14, 18, 22, 24, 30, 32, 34, 35, 36, 38, 41, 42, 45, 47, 49, 56, 57, 60, 62, 65, 66, 67, 68, 70, 71, 73, 74, 75, 77, 78, 80, 82, 85, 86, 88, 91, 92, 93, 94, 95, 98}; }
			bool begin(std::string& why) override { return blit.start(why) && screen.Start(why); }
			void end() override { screen.Drop(); blit.drop(); }
			void size(int, int h, double) override { screen.Lines(std::min(h, 480)); }
			void select(int i) override { std::lock_guard<std::mutex> l(m); wanted = i; }
			void hear(const float* s, int n) override
			{
				std::lock_guard<std::mutex> l(m);
				fresh.insert(fresh.end(), s, s + n * 2);
				if (fresh.size() > 19200) fresh.erase(fresh.begin(), fresh.end() - 19200);
			}
			bool step(bool) override		// each picture comes out of the one before, so all are drawn. When late, it goes on a little slower
			{
				{
					std::unique_lock<std::mutex> l(m);
					cv.wait_for(l, std::chrono::milliseconds(12), [&] { return ready || broken; });
					if (!ready) return false;
					std::swap(now, next[0]);
					std::swap(next[0], next[1]);
					ready--;
				}
				cv.notify_all();
				screen.Play(now);
				return true;
			}
			void draw(unsigned fbo, int w, int h, double aspect, float alpha) override { if (screen.Picture()) blit.draw(screen.Picture(), screen.Width(), screen.Height(), 16.0 / 9, false, false, fbo, w, h, aspect, alpha); }
			bool failed() const override { std::lock_guard<std::mutex> l(m); return broken; }
			double beside() const override { std::lock_guard<std::mutex> l(m); return ms; }
		private:
			void work()
			{
				std::unique_lock<std::mutex> l(m);
				while (!quit)
				{
					cv.wait(l, [&] { return ready < 2 || quit; });
					if (quit) return;
					const int want = wanted;
					wanted = -1;
					// A sixtieth of a second for each step, or all of it when it waits too long
					const size_t part = fresh.size() > 6400 ? fresh.size() : std::min<size_t>(fresh.size(), 1600);
					sound.assign(fresh.begin(), fresh.begin() + part);
					fresh.erase(fresh.begin(), fresh.begin() + part);
					l.unlock();
					auto t = std::chrono::steady_clock::now();
					bool right = true;
					float bands[20];
					ears.Hear(sound.data(), sound.size() / 2);
					ears.Bands(bands);
					try { if (want >= 0) p->Select(want); p->Next(bands, made); }
					catch (const std::exception& x) { fprintf(stderr, "neon: %s\n", x.what()); right = false; }
					const double took = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
					l.lock();
					ms = ms > 0 ? ms * 0.95 + took * 0.05 : took;
					if (right) std::swap(next[ready++], made);
					broken = !right;
					cv.notify_all();
					if (broken) return;
				}
			}
			std::unique_ptr<neon::Player> p;
			neon::Screen screen;
			neon::Ears ears;
			gl::Blit blit;
			mutable std::mutex m;
			std::condition_variable cv;
			std::vector<float> fresh, sound;
			neon::Frame next[2], made, now;		// next: only with the lock
			int ready = 0;
			bool broken = false, quit = false;
			int wanted = -1;
			double ms = 0;
			std::thread thread;
		};

		class Old : public LightSynth		// the program itself runs in a small machine
		{
		public:
			Old(std::unique_ptr<old::Show> show, bool thin) : s(std::move(show)), thin(thin) { look.length = thin ? 0.8f : 0.4f; }
			int count() const override { return s->Count(); }
			std::string name(int i) const override { return s->Name(i); }
			std::vector<int> chosen() const override
			{
				const std::vector<int> quiet = s->Quiet();
				std::vector<int> a;
				for (int i = 0; i < s->Count(); i++) if (std::find(quiet.begin(), quiet.end(), i) == quiet.end()) a.push_back(i);
				return a;
			}
			std::vector<int> flashing() const override { return s->Hard(); }
			bool begin(std::string& why) override { return blit.start(why) && look.start(why); }
			void end() override { look.drop(); blit.drop(); own.drop(); }
			void size(int, int, double) override {}
			void select(int i) override { s->Select(i); look.clear(); }
			void hear(const float* p, int n) override { s->Hear(p, n); }
			void hold(bool on) override { s->Hold(on); }
			bool failed() const override { return s->Lost(); }
			bool step(bool wanted) override		// it makes about 50 pictures a second
			{
				due += s->Rate() / 60;
				if (due >= 1) { due = std::min(due - 1, 1.0); s->Next(); passed += 1 / s->Rate(); }
				if (!wanted || !passed || !s->Pixels()) return false;
				const int w = s->Width(), h = s->Height();
				look.next(s->Pixels(), w, h, (float)s->X(), (float)s->Y(), OldHue(s->Pixels(), w * h), (float)std::min(passed, 0.1));
				passed = 0;
				return true;
			}
			void draw(unsigned fbo, int w, int h, double aspect, float alpha) override
			{
				if (alpha >= 1) { look.draw(fbo, w, h); return; }
				if (!own.make(w, h, GL_RGBA8)) return;
				look.draw(own.fbo, w, h);		// upside down, so that blit turns it over twice
				blit.draw(own.tex, w, -h, aspect, false, false, fbo, w, h, aspect, alpha);
			}
			bool black() const override
			{
				const uint32_t* p = s->Pixels();
				if (!p) return false;
				const size_t n = size_t(s->Width()) * size_t(s->Height());
				if (!thin) return dark(p, n);
				size_t lit = 0;		// fine lines and points: dark on average, and still something to see
				for (size_t i = 0; i < n; i++) lit += (p[i] & 255) + (p[i] >> 8 & 255) + (p[i] >> 16 & 255) > 90;
				return lit * 1000 < n;
			}
		private:
			std::unique_ptr<old::Show> s;
			bool thin;
			OldLook look;
			gl::Blit blit;
			gl::Target own;
			double due = 1, passed = 0;
		};

		template<class T> std::unique_ptr<LightSynth> loaded(const Bytes& b, std::string& why)
		{
			auto s = std::make_unique<T>();
			if (!s->load(b, why)) return nullptr;
			return s;
		}
		std::unique_ptr<LightSynth> old(std::unique_ptr<old::Show> (*make)(const Bytes&, std::string*), const Bytes& b, bool thin, std::string& why)
		{
			auto s = make(b, &why);
			if (!s) return nullptr;
			return std::make_unique<Old>(std::move(s), thin);
		}
	}

	std::unique_ptr<LightSynth> makeSynth(Engine e, const std::string& share, const std::string& own, std::string& why)
	{
		static const char* const files[] = {"", "VirtualLightMachine.jag", "", "", "Psychedelia.d64", "Colourspace.atr", "ColourspaceST.msa", "TripATron.tos", ""};
		Bytes b;
		const std::string path = info(e).file ? own + "/" + info(e).id + ".kept" : share + "/" + files[(int)e];
		if (!readFile(path, b)) { why = "no " + path; return nullptr; }
		switch (e)
		{
		case Engine::Vlm: return loaded<Vlm>(b, why);
		case Engine::Vlm2: return loaded<Vlm2>(b, why);
		case Engine::Neon: return loaded<Neon>(b, why);
		case Engine::Psychedelia: return old(old::Psychedelia, b, false, why);
		case Engine::Colourspace: return old(old::Colourspace, b, false, why);
		case Engine::ColourspaceST: return old(st::ColourspaceSt, b, true, why);
		case Engine::TripATron: return old(st::TripATron, b, true, why);
		default: why = "not a light synth"; return nullptr;
		}
	}

	std::string keepFile(Engine e, const std::string& file, const std::string& own)
	{
		Bytes b, o;
		if (!readFile(file, b)) return "The file cannot be read";
		std::string why;
		if (e == Engine::Neon)
		{
			if (why = neon::Player::Keep(b, o); !why.empty()) return why;
			b = pack(MarkNeon, o);
		}
		else
		{
			vlm2::Firmware fw;
			if (!vlm2::LoadFirmware(b, fw, why)) return why;
			put(o, (uint32_t)fw.bank.size()); o.insert(o.end(), fw.bank.begin(), fw.bank.end());
			put(o, (uint32_t)fw.bands.size()); o.insert(o.end(), fw.bands.begin(), fw.bands.end());
			o.insert(o.end(), fw.version.begin(), fw.version.end());
			b = pack(Mark2, o);
		}
		const std::string to = own + "/" + info(e).id;
		if (b.empty() || !std::ofstream(to + ".kept", std::ios::binary).write((const char*)b.data(), (std::streamsize)b.size())) return "There is no room to keep it";
		auto s = makeSynth(e, "", own, why);		// it must also start
		if (s && s->count() < 100) { s.reset(); why = "It is not the right version"; }
		if (!s) { remove((to + ".kept").c_str()); return why; }
		std::ofstream(to + ".txt") << listOf(*s);
		return "";
	}

	std::string listOf(const LightSynth& s)
	{
		std::vector<char> comes(s.count()), hard(s.count());
		for (int i : s.chosen()) comes[i] = 1;
		for (int i : s.flashing()) if (i < s.count()) hard[i] = 1;
		std::string t;
		for (int i = 0; i < s.count(); i++) t += s.name(i) + "\t" + (comes[i] ? "1" : "0") + "\t" + (hard[i] ? "1" : "0") + "\n";
		return t;
	}
}
