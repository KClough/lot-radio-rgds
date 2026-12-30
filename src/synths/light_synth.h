// The light synths of the Lightsynth Collection (Jeff Minter's Psychedelia, Colourspace, Trip-A-Tron, Virtual Light Machine, VLM-2 and Neon, brought to
// the PC by jedeyesniv-art, code under MIT-0) with one face: sound in, pictures out. The twin of the Apple TV app's synths.h, on OpenGL ES 3.
#pragma once
#include "core/engines.h"
#include <memory>
#include <string>
#include <vector>

namespace ba
{
	// Everything below begin() belongs to the thread with the OpenGL context
	class LightSynth
	{
	public:
		virtual ~LightSynth() = default;
		virtual int count() const = 0;
		virtual std::string name(int effect) const = 0;
		virtual std::vector<int> chosen() const = 0;		// those that come by themselves
		virtual std::vector<int> flashing() const { return {}; }	// those that flash harder than the limit of WCAG 2.3.1

		virtual bool begin(std::string& why) = 0;			// makes what it needs on the graphics chip
		virtual void end() = 0;								// gives it back. Not begun again after that
		virtual void size(int w, int h, double aspect) = 0;
		virtual void select(int effect) = 0;
		virtual void hear(const float* stereo, int frames) = 0;		// 48 kHz
		virtual bool step(bool wanted) = 0;		// a sixtieth of a second further. wanted: its picture will be drawn. False: there is no new one
		virtual void draw(unsigned fbo, int w, int h, double aspect, float alpha) = 0;	// alpha: over what is there
		virtual void hold(bool) {}				// locked: it stays as it is, and the music still plays it
		virtual bool black() const { return false; }	// the last picture is as good as black
		virtual bool failed() const { return false; }	// it stopped for good
		virtual double beside() const { return 0; }		// milliseconds that another thread works for one picture
	};

	// share: the app's own files. own: the folder with the parts kept of the user's files. Can take a second or more; needs no OpenGL
	std::unique_ptr<LightSynth> makeSynth(Engine e, const std::string& share, const std::string& own, std::string& why);
	// Takes the part that the engine needs out of the user's nuon.zip or dash.xex, and checks that it starts. Empty: it is kept in own
	std::string keepFile(Engine e, const std::string& file, const std::string& own);
	// Name, whether it comes by itself, whether it flashes hard: one line for each effect. So the names are known without a start
	std::string listOf(const LightSynth& s);
}
