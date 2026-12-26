// Plays a test video (airplay-tests/make-video.py) through the real player and speaker, and prints when each numbered flash is
// shown, to compare with when a silent AirPlay receiver plays the beep of the same number. sync-test <url> <live 0|1> <sender> <steps>
// Steps: wait:ms, pause, play, seek:seconds, air:a.b.c.d, here, stop, open:seconds, live:0|1,
// novideo, video, lag:seconds. "ear" is when the visuals hear a beep
#include "player/outputs.h"
#include "player/player.h"
#include <SDL.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <unistd.h>

using namespace ba;

int main(int argc, char** argv)
{
	if (argc < 5) return 2;
	setvbuf(stdout, nullptr, _IOLBF, 0);
	SDL_Init(SDL_INIT_AUDIO);
	auto wall = [] { return (long long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count(); };
	auto speaker = std::make_shared<Speaker>();
	auto outputs = makeOutputs(speaker, argv[3]);
	outputs->volume(100);
	auto player = makePlayer("", 720, speaker);
	bool live = atoi(argv[2]);
	uint64_t req = 0;
	std::istringstream steps(argv[4]);
	std::string s;
	bool lit = false, waited = false, alone = false;
	std::vector<int16_t> heard;
	int64_t quiet = 0;
	speaker->ear.listen(true);
	for (int64_t next = 0; ;)
	{
		int64_t now = player->clockMs();
		if (now >= next)
		{
			if (!std::getline(steps, s, ',')) break;
			next = now;
			printf("%lld step %s pos=%.2f\n", wall(), s.c_str(), player->position());
			size_t c = s.find(':');
			std::string k = s.substr(0, c), v = c == std::string::npos ? "" : s.substr(c + 1);
			if (k == "wait") next = now + atoi(v.c_str());
			else if (k == "pause") player->pause(true);
			else if (k == "play") player->pause(false);
			else if (k == "live") live = atoi(v.c_str());
			else if (k == "seek" || k == "open") player->open(++req, argv[1], live, atof(v.c_str()), k == "seek");
			else if (k == "stop") player->close();
			else if (k == "novideo" || k == "video") player->setVideo(k == "video");
			else if (k == "air") { Receiver r; r.host = v; r.txt = "features=0x445F8A00,0x1C340 flags=0x4 model=Test"; outputs->again(); outputs->choose(&r, true); }
			else if (k == "lag") speaker->setLag(atof(v.c_str()));		// as Bluetooth headphones
			else if (k == "here") outputs->choose(nullptr, true);
		}
		int waitMs = 5;
		if (player->pump(now, waitMs))
		{
			const Picture& p = *player->picture();
			bool on = p.plane[0][p.h / 4 * p.pitch[0] + p.w / 2] > 128;
			int n = 0;
			for (int i = 0; i < 7; i++) n |= (p.plane[0][p.h * 3 / 4 * p.pitch[0] + p.w * (2 * i + 1) / 14] > 128) << i;
			if (on && !lit) printf("%lld flash %d pos=%.3f\n", wall(), n, player->position());
			lit = on;
		}
		speaker->ear.heard(heard);
		for (size_t i = 0; i < heard.size(); i += 2)
		{
			if (std::abs(heard[i]) < 1000) { quiet++; continue; }
			if (quiet > 9600) printf("%lld ear pos=%.3f\n", wall() - (long long)(heard.size() - i) / 96, player->position());
			quiet = 0;
		}
		if (player->soundOnly() != alone) printf("%lld sound-only %d pos=%.2f\n", wall(), alone = !alone, player->position());
		if (player->waiting() != waited) printf("%lld waiting %d pos=%.2f\n", wall(), waited = !waited, player->position());
		if (outputs->trouble() != CastErr::None) printf("%lld lost pos=%.2f\n", wall(), player->position());
		PlayerEvent e;
		while (player->poll(e)) printf("%lld event %s pos=%.2f\n", wall(), e.type == PlayerEvent::Started ? "started" : errText(e.err), player->position());
		usleep(1000 * std::min(waitMs, 3));
	}
	player.reset();
	speaker->close();
	fflush(stdout);
	_exit(0);
}
