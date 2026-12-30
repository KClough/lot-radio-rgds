// The visuals for the top screen: MilkDrop, drawn by projectM, and the light synths. From the Banana Air fork.
// They are drawn in a thread of their own with its own OpenGL ES 3 context, which shares textures with the top panel's SDL renderer.
// A slow visual or a shader that takes long to compile therefore never holds up the buttons or the sound.
// What is shown and when is decided elsewhere (core/visuals.h); this follows orders and tells what happened.
#pragma once
#include "core/visuals.h"
#include "player/speaker.h"
#include <SDL.h>
#include <atomic>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace ba
{
	class LightSynth;

	class Visualizer
	{
	public:
		// Two shapes with about as many pixels: as wide as the video, and the whole 4:3 panel
		static constexpr int WideW = 720, WideH = 405, FullW = 640, FullH = 480, W = WideW, H = FullH, Fps = 30, Seconds = 25;

		struct Order
		{
			Pick pick;
			unsigned turn = 0;		// 0: nothing to show yet. Another number: it begins (again)
			bool held = false;		// it stays: its time does not end, and it is not left out for being black or slow
			int level = 0;			// 1 and 2: with fewer dots
		};
		struct News { enum What { Ready, Lost, Over, Leaves, Slow } what; Engine engine; unsigned turn; };

		// share, own: the app's files, and the folder with what was kept of the user's files. pack: MilkDrop's presets
		Visualizer(SDL_Renderer* top, std::shared_ptr<Speaker> speaker, const Pack& pack, const std::string& share, const std::string& own);
		~Visualizer();
		Visualizer(const Visualizer&) = delete;
		Visualizer& operator=(const Visualizer&) = delete;

		bool ok() const { return !broken; }	// false: no OpenGL ES 3, so the video is shown
		void run(bool on, bool full);		// the first time, it makes the context and the textures
		void order(const Order& o);
		void prepare(Engine e);				// starts it, while the others go on. Its news: Ready or Lost
		void forget(Engine e);				// it has other files now
		std::vector<News> news();			// since the last call
		void release();						// gives them back, so that nothing of it is on the GPU while the video plays
		void presented();					// call it after a picture was shown
		bool fresh();						// true once for each new picture
		bool has() { std::lock_guard<std::mutex> l(m); return ready >= 0 || shown >= 0; }	// there is a picture to show, maybe an old one
		SDL_Texture* picture(SDL_Rect& part);	// the newest picture, upside down, and the part of the texture it fills. Null before the first one. Valid until the next call
		std::string report();				// for the log: what was drawn since the last call, and how fast

	private:
		static constexpr int Buffers = 3;
		struct Act;
		bool start();
		void work();
		void tell(News n) { std::lock_guard<std::mutex> l(m); told.push_back(n); }

		SDL_Renderer* top;
		std::shared_ptr<Speaker> speaker;
		const Pack& pack;
		std::string share, own;
		void *display = nullptr, *context = nullptr;
		SDL_Texture* tex[Buffers] = {};
		unsigned id[Buffers] = {};
		SDL_Rect size[Buffers] = {};

		std::mutex m;
		std::condition_variable cv;
		bool on = false, whole = false, quit = false, isNew = false;
		int ready = -1, shown = -1;			// ready: finished and not yet picked up
		Order want;
		std::vector<Engine> asked, dropped;
		std::vector<News> told;
		struct Made { Engine engine; std::unique_ptr<LightSynth> synth; unsigned round; };
		std::vector<Made> made;				// by the loaders, for the drawing thread
		std::vector<std::thread> loaders;
		int pictures = 0, late = 0;			// for report()
		double busy = 0, worst = 0, beside = 0;
		std::atomic<bool> broken{false};
		std::thread thread;
		std::atomic<bool> quitting{false};		// for the test load
	};
}
