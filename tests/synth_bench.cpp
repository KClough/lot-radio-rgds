// Runs the light synths without a screen: synth-bench <share> <own> <out> <engine> [effect|all] [frames] [w h] [lists]
// Writes the last picture as PPM into out ("-": none) and tells how long the pictures took. "lists <folder>": only writes the names. "keep <engine> <file> <own>"
#include "synths/light_synth.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl31.h>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
using namespace ba;
using Clock = std::chrono::steady_clock;
static double ms(Clock::time_point a) { return std::chrono::duration<double, std::milli>(Clock::now() - a).count(); }

int main(int n, char** a)
{
	if (n > 4 && !strcmp(a[1], "keep")) { std::string r = keepFile(engineOf(a[2]), a[3], a[4]); printf("%s: %s\n", a[2], r.empty() ? "kept" : r.c_str()); return !r.empty(); }
	if (n > 3 && !strcmp(a[1], "lists"))
	{
		for (int i = 1; i < Engines; i++)
		{
			std::string why;
			if (info((Engine)i).file) continue;
			auto s = makeSynth((Engine)i, a[2], "", why);
			if (!s) { printf("%s: %s\n", info((Engine)i).id, why.c_str()); return 1; }
			std::ofstream(std::string(a[3]) + "/" + info((Engine)i).id + ".txt") << listOf(*s);
		}
		return 0;
	}
	if (n < 5) return 2;
	const Engine e = engineOf(a[4]);
	const int frames = n > 6 ? atoi(a[6]) : 300, w = n > 8 ? atoi(a[7]) : 720, h = n > 8 ? atoi(a[8]) : 405;
	auto get = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
	EGLDisplay d = get ? get(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr) : EGL_NO_DISPLAY;
	EGLint major, minor, count = 0;
	EGLConfig c = nullptr;
	const EGLint want[] = {EGL_SURFACE_TYPE, 0, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_NONE}, version[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
	if (!eglInitialize(d, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API)) { puts("no EGL"); return 1; }
	eglChooseConfig(d, want, &c, 1, &count);
	EGLContext x = eglCreateContext(d, c, EGL_NO_CONTEXT, version);
	if (!eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, x)) { puts("no context"); return 1; }
	printf("%s, %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));
	std::string why;
	auto t = Clock::now();
	auto s = makeSynth(e, a[1], a[2], why);
	if (!s) { printf("%s: %s\n", a[4], why.c_str()); return 1; }
	double made = ms(t);
	t = Clock::now();
	if (!s->begin(why)) { printf("%s: %s\n", a[4], why.c_str()); return 1; }
	printf("%s: %d effects, ready in %.0f ms, graphics in %.0f ms\n", a[4], s->count(), made, ms(t));
	const double aspect = (double)w / h;
	s->size(w, h, aspect);
	GLuint tex, fbo;
	glGenTextures(1, &tex); glBindTexture(GL_TEXTURE_2D, tex); glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, w, h);
	glGenFramebuffers(1, &fbo); glBindFramebuffer(GL_FRAMEBUFFER, fbo); glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
	std::vector<int> which;
	if (n > 5 && !strcmp(a[5], "all")) which = s->chosen(); else which.push_back(n > 5 ? atoi(a[5]) : s->chosen()[0]);
	std::vector<float> pcm(1600);
	double time = 0;
	for (int i : which)
	{
		s->select(i);
		double cpu = 0, all = 0, worst = 0;
		for (int f = 0; f < frames; f++)		// 30 pictures a second, two steps for each
		{
			auto from = Clock::now();
			for (int k = 0; k < 2; k++)
			{
				for (int j = 0; j < 800; j++, time += 1 / 48000.0)
				{
					double beat = std::exp(-std::fmod(time, 0.5) * 9);
					float v = float(0.5 * beat * sin(time * 2 * M_PI * 60) + 0.12 * sin(time * 2 * M_PI * 440) * (0.5 + 0.5 * sin(time * 3)) + 0.05 * sin(time * 2 * M_PI * 3000) * std::exp(-std::fmod(time, 0.125) * 40));
					pcm[j * 2] = v; pcm[j * 2 + 1] = v * 0.9f;
				}
				s->hear(pcm.data(), 800);
				s->step(k == 1);
			}
			s->draw(fbo, w, h, aspect, 1);
			double c1 = ms(from);
			glFinish();
			double m = ms(from);
			cpu += c1; all += m; worst = std::max(worst, m);
		}
		printf("%s %d (%s): %.1f ms a picture, %.1f before the graphics chip, worst %.0f, beside %.1f ms a step%s%s, gl %x\n", a[4], i, s->name(i).c_str(), all / frames, cpu / frames, worst, s->beside(), s->black() ? ", BLACK" : "", s->failed() ? ", FAILED" : "", glGetError());
		fflush(stdout);
		if (strcmp(a[3], "-"))
		{
			std::vector<uint8_t> px(size_t(w) * h * 4), row(w * 3);
			glBindFramebuffer(GL_FRAMEBUFFER, fbo);
			glPixelStorei(GL_PACK_ALIGNMENT, 1);
			glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
			std::ofstream o(std::string(a[3]) + "/" + a[4] + "-" + std::to_string(i) + ".ppm", std::ios::binary);
			o << "P6 " << w << " " << h << " 255\n";
			for (int y = h - 1; y >= 0; y--) { for (int k = 0; k < w; k++) memcpy(&row[k * 3], &px[(size_t(y) * w + k) * 4], 3); o.write((char*)row.data(), row.size()); }
		}
	}
	s->end();
}
