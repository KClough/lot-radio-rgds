// AirPlay: finding speakers on the network, and choosing where the sound goes.
#include "core/bluetooth.h"
#include "core/receiver.h"
#include "core/sound.h"
#include <cstdio>
#include <deque>
#include <fstream>
#include <memory>
#include <unistd.h>

using namespace ba;
static int bad = 0;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); bad++; } } while (0)
#define EQ(a, b) CHECK((a) == (b))

static std::string dnsName(std::initializer_list<const char*> labels) { std::string s; for (std::string l : labels) s += (char)l.size() + l; return s + '\0'; }
static std::string be16(int v) { return {(char)(v >> 8), (char)v}; }
static std::string record(const std::string& name, int type, const std::string& data, int ttl = 120) { return name + be16(type) + be16(1) + be16(0) + be16(ttl) + be16((int)data.size()) + data; }
static std::string answer(int n, const std::string& records) { return std::string("\0\0\x84\0\0\0", 6) + be16(n) + std::string(4, '\0') + records; }

static void testMdns()
{
	MdnsList l;
	auto take = [&](const std::string& p, int64_t now = 0) { l.take((const uint8_t*)p.data(), p.size(), now); };
	const std::string service = dnsName({"_airplay", "_tcp", "local"}), full = dnsName({"Mr. Room", "_airplay", "_tcp", "local"}), host = dnsName({"box", "local"});
	auto txt = [](std::initializer_list<const char*> v) { std::string s; for (std::string x : v) s += (char)x.size() + x; return s; };
	EQ(l.questions(0).size(), (size_t)1);
	EQ(l.questions(0)[0], std::string("\0\0\0\0\0\1\0\0\0\0\0\0", 12) + service + be16(12) + be16(1));

	// The answer may come in pieces, and a name may contain a dot. What is missing is asked for
	take(answer(1, record(service, 12, full)));
	EQ(l.found().size(), (size_t)0);
	EQ(l.questions(0).size(), (size_t)2);
	std::string srv = record(full, 33, be16(0) + be16(0) + be16(7001) + host), info = record(full, 16, txt({"deviceid=AA:BB", "flags=0x4", "model=WiiM Mini", "manufacturer=Linkplay Technology Inc."}));
	take(answer(2, srv + info));
	EQ(l.found().size(), (size_t)0);
	EQ(l.questions(0)[1], std::string("\0\0\0\0\0\1\0\0\0\0\0\0", 12) + host + be16(1) + be16(1));
	take(answer(1, record(host, 1, std::string("\xC0\0\2\x95", 4))));
	EQ(l.found().size(), (size_t)1);
	Receiver r = l.found()[0];
	EQ(r.name, std::string("Mr. Room"));
	EQ(r.id, std::string("AA:BB"));
	EQ(r.host, std::string("192.0.2.149"));
	EQ(r.port, 7001);
	EQ(r.txt, std::string("deviceid=AA:BB flags=0x4 model=WiiM Mini manufacturer=Linkplay Technology Inc."));
	EQ(r.field("model"), std::string("WiiM Mini"));
	EQ(r.field("manufacturer"), std::string("Linkplay Technology Inc."));
	EQ(r.field("id"), std::string(""));
	EQ(r.model(), std::string("Linkplay WiiM Mini"));
	CHECK(!r.asksCode());
	for (const char* t : {"flags=0x18644 model=AppleTV14,1", "flags=0x8", "flags=0x4 pw=true"}) { Receiver x; x.txt = t; CHECK(x.asksCode()); }
	Receiver tv;
	tv.txt = "model=AppleTV14,1";
	EQ(tv.model(), std::string("Apple TV"));

	// A question, other services, and broken packets of every length change nothing. Loops in names end
	std::string all = answer(3, srv + info + record(host, 1, "\1\2\3\4"));
	MdnsList other;
	for (size_t n = 0; n < all.size(); n++) other.take((const uint8_t*)all.data(), n, 0);
	EQ(other.found().size(), (size_t)0);
	std::string question = all;
	question[2] = 0;
	MdnsList quiet;
	quiet.take((const uint8_t*)question.data(), question.size(), 0);
	EQ(quiet.questions(0).size(), (size_t)1);
	take(answer(1, std::string("\xC0\x0C", 2) + be16(12)));
	take(answer(1, record(dnsName({"_raop", "_tcp", "local"}), 12, dnsName({"X", "_raop", "_tcp", "local"}))));
	EQ(l.found().size(), (size_t)1);
	unsigned seed = 7;
	for (int i = 0; i < 20000; i++)
	{
		std::string p = all;
		for (int k = 0; k < 4; k++) { seed = seed * 1103515245 + 12345; p[2 + (seed >> 8) % (p.size() - 2)] = (char)(seed >> 20); }
		MdnsList x;
		x.take((const uint8_t*)p.data(), p.size(), 0);
		x.found();
		x.questions(0);
	}

	// It says goodbye, or stops answering
	take(answer(1, record(service, 12, full, 0)));
	EQ(l.found().size(), (size_t)0);
	take(all, 1000);
	EQ(l.found().size(), (size_t)0);		// the name with its capitals comes with the PTR record
	take(answer(1, record(service, 12, full)), 1000);
	EQ(l.found().size(), (size_t)1);
	l.expire(20000);
	EQ(l.found().size(), (size_t)1);
	l.expire(22000);
	EQ(l.found().size(), (size_t)0);
	for (const char* bad : {"", "-x", "1.2.3", "1.2.3.4.5", "256.1.1.1", "0.1.1.1", "a.b.c.d", "1.2.3.4 "}) CHECK(!validHost(bad));
}

struct FakeOutputs : IOutputs
{
	std::vector<Receiver> list;
	bool can = true, looking = false, fresh = false, cast = false, moved = false;
	int chosen = 0, agains = 0, level = -1;
	std::string host, wifi = "Home";
	CastErr bad = CastErr::None;
	bool usable() const override { return can; }
	void look(bool on) override { looking = on; }
	bool poll(std::vector<Receiver>& r) override { if (!fresh || !looking) return false; fresh = false; r = list; return true; }
	void choose(const Receiver* r, bool now) override { chosen++; moved = now; host = r ? r->host : ""; cast = r; }
	bool casting() const override { return cast; }
	CastErr trouble() override { CastErr e = bad; bad = CastErr::None; return e; }
	void again() override { agains++; }
	void volume(int percent) override { level = percent; }
	std::string network() override { return wifi; }
	void answer(std::initializer_list<const char*> names)
	{
		list.clear();
		for (const char* n : names) { Receiver r; r.id = std::string("id-") + n; r.name = n; r.host = "10.0.0." + std::to_string(n[0]); r.txt = "flags=0x4"; list.push_back(r); }
		fresh = true;
	}
};

static void testSound()
{
	const std::string file = "/tmp/lot-radio-sound-test-" + std::to_string(getpid()) + ".json";
	using Page = Sound::Page;
	int64_t now = 1000;
	{
		FakeOutputs out;
		Sound s(out, file);
		int moves = 0;
		s.onMove = [&] { moves++; };
		auto run = [&](int ms) { for (int i = 0; i < ms; i += 50) s.tick(now += 50); };
		auto tap = [&](int x, int y) { s.touch(Touch::Down, x, y, now); s.touch(Touch::Up, x, y, now); };
		s.start();
		CHECK(out.level == 30 && !out.chosen && !s.airplay() && s.name() == "This device");
		s.open();
		CHECK(s.page() == Page::Output && s.cursor() == 0);
		s.button(Btn::Right, now, false);		// no volume while the sound is here
		CHECK(s.volume() == 30);
		s.button(Btn::Down, now, false); s.button(Btn::A, now, false);
		run(100);
		CHECK(s.page() == Page::Speakers && out.looking && !s.foundNone());
		s.button(Btn::A, now, false); s.button(Btn::Down, now, false);		// nothing there yet
		CHECK(s.page() == Page::Speakers && s.cursor() == 0 && !out.chosen);
		run(6000);
		CHECK(s.foundNone());
		out.answer({"Kitchen", "Office"});
		run(100);
		s.button(Btn::Down, now, false);
		// Another speaker appears above while the finger is down: the cursor stays on Office, and the touch does not choose Kitchen
		s.touch(Touch::Down, 100, 150, now);
		out.answer({"Bath", "Kitchen", "Office"});
		run(100);
		s.touch(Touch::Up, 100, 150, now);
		CHECK(s.cursor() == 2 && !out.chosen);
		s.button(Btn::A, now, false);
		run(100);
		CHECK(s.page() == Page::Shut && out.moved && out.host == "10.0.0.79" && !out.looking && s.name() == "Office" && moves == 1);

		// The volume, on the page and with the handheld's keys, which do nothing for the handheld's own sound
		s.open();
		CHECK(s.cursor() == 1);
		s.button(Btn::Left, now, false);
		CHECK(out.level == 25);
		tap(lay::louder.x + 5, lay::louder.y + 5); tap(lay::louder.x + 5, lay::louder.y + 5);
		CHECK(out.level == 35);
		s.volumeKey(-1, now);
		CHECK(out.level == 30 && s.notice() == "Office  30%");
		run(2000);
		CHECK(s.notice().empty());
		out.cast = false; s.volumeKey(1, now); CHECK(s.volume() == 30);
		s.button(Btn::Left, now, false);
		s.button(Btn::B, now, false);
		CHECK(s.page() == Page::Shut);

	}
	{
		// Kept for the next start, which looks once more because the address may have changed
		FakeOutputs out;
		Sound s(out, file);
		auto run = [&](int ms) { for (int i = 0; i < ms; i += 50) s.tick(now += 50); };
		s.start();
		CHECK(!s.airplay() && s.volume() == 25 && !out.chosen);		// the network is not known yet
		run(100);
		CHECK(s.airplay() && out.host == "10.0.0.79");
		CHECK(out.looking);
		out.answer({"Office"});
		out.list[0].host = "10.0.0.200";
		run(100);
		CHECK(!out.looking && out.host == "10.0.0.200" && out.moved);
		// Back to this device, by touch
		s.open();
		s.touch(Touch::Down, 100, lay::soundList.y + 20, now); s.touch(Touch::Up, 100, lay::soundList.y + 20, now);
		CHECK(s.page() == Page::Shut && !s.airplay() && out.host.empty() && out.moved);
		int before = out.chosen;
		s.open(); s.button(Btn::A, now, false);
		CHECK(out.chosen == before);		// it was this device already
		// A long list scrolls under the finger without choosing, and B goes back one step at a time
		s.open(); s.button(Btn::Down, now, false); s.button(Btn::A, now, false);
		run(50);
		out.answer({"A", "B", "C", "D", "E", "F", "G", "H", "I", "J"});
		run(50);
		s.touch(Touch::Down, 100, 400, now); for (int y = 390; y >= 100; y -= 10) s.touch(Touch::Move, 100, y, now); s.touch(Touch::Up, 100, 100, now);
		CHECK(s.page() == Page::Speakers && s.scrolled() == 10 * lay::SoundRowH - lay::soundList.h);
		s.button(Btn::B, now, false);
		CHECK(s.page() == Page::Output);
		s.button(Btn::B, now, false);
		CHECK(s.page() == Page::Shut);
	}
	// From before the whole scale: as loud as it was. The new value is not halved again
	for (auto& x : std::vector<std::pair<std::string, int>>{{"{\"volume\":80}", 40}, {"{\"level\":80}", 80}, {"{\"level\":100,\"volume\":80}", 100}})
	{
		{ std::ofstream f(file); f << x.first; }
		FakeOutputs out;
		Sound s(out, file);
		s.start();
		EQ(out.level, x.second);
	}
	// A damaged or edited file is not used
	for (const char* text : {"", "{", "[]", "{\"airplay\":true,\"id\":\"a\",\"name\":\"b\",\"host\":\"--dacp\",\"port\":7000}", "{\"speakers\":[{\"network\":\"Home\",\"id\":\"a\",\"name\":\"b\",\"host\":\"--dacp\",\"port\":7000},{\"network\":\"\",\"id\":\"a\",\"name\":\"b\",\"host\":\"10.0.0.1\",\"port\":7000},7]}", "{\"airplay\":true,\"id\":\"a\",\"name\":\"b\",\"host\":\"10.0.0.1\",\"port\":7000}", "{\"airplay\":true,\"id\":\"a\",\"name\":\"b\",\"host\":\"10.0.0.1\",\"port\":0}"})
	{
		{ std::ofstream f(file); f << text; }
		FakeOutputs out;
		Sound s(out, file);
		s.start();
		s.tick(now += 50);
		CHECK(!s.airplay() && !out.chosen);
	}
	unlink(file.c_str());
}

static void testBluetoothTexts()
{
	const std::string a = "AA:BB:CC:DD:EE:01", b = "AA:BB:CC:DD:EE:02";
	auto v = parseBtDevices("junk\n" + b + "\t0\t0\tother\tZed\n" + a + "\t1\t0\taudio\tXM4\r\nAA:BB:CC:DD:EE:03\t1\t1\tgamepad\tPad\n" + b + "\t0\t0\tother\tTwice\nAA:BB:CC:DD:EE:0;\t0\t0\tother\tBad\n");
	EQ(v.size(), (size_t)2);
	CHECK(v[0].mac == a && v[0].name == "XM4" && v[0].paired && v[1].name == "Zed" && !v[1].paired);
	// A speaker's low energy side: linked, but it can't play. Only a paired one counts as connected
	const std::string objects = "   object path \"/org/bluez/hci0/dev_1\"\n dict entry(\n string \"Address\"\n variant   string \"" + a + "\"\n )\n dict entry(\n string \"AddressType\"\n variant   string \"random\"\n )\n"
		" dict entry(\n string \"Address\"\n variant   string \"" + b + "\"\n )\n dict entry(\n string \"AddressType\"\n variant   string \"public\"\n )\n string \"Name\"\n variant  string \"random\"\n";
	auto silent = silentAddresses(objects);
	CHECK(silent.size() == 1 && silent.count(a) && silentAddresses("").empty());
	v = parseBtDevices(a + "\t0\t1\tother\tOB-4 LE\n" + b + "\t0\t1\tother\tOB-4\n", silent);
	CHECK(v.size() == 1 && v[0].name == "OB-4" && !v[0].connected);
	EQ(parseBtDevices(a + "\t1\t1\taudio\tXM4\n", silent).size(), (size_t)1);

	const std::string sound = "object path \"/org/bluez/hci0/dev_AA_BB_CC_DD_EE_01\"\n string \"Volume\"\n variant uint16 9\n object path \"/org/bluez/hci0/dev_AA_BB_CC_DD_EE_01/sep1/fd0\"\n string \"Device\"\n variant object path \"/x\"\n string \"Volume\"\n variant    uint16 31\n";
	CHECK(ownVolume(sound, a) == 31 && ownVolume(sound, b) == -1 && ownVolume("", a) == -1);

	const std::string conf = "# bluetooth: on or off\naccent = blue\n bluetooth = off\nbt_audio = latency\nbluetooth=off\n";
	EQ(settingOf(conf, "bluetooth"), std::string("off"));
	EQ(withSetting(conf, "bluetooth", "on"), std::string("# bluetooth: on or off\naccent = blue\nbluetooth = on\nbt_audio = latency\n"));
	EQ(withSetting("", "bluetooth", "on"), std::string("bluetooth = on\n"));
}

struct FakeBluetooth : IBluetooth
{
	BtState s;
	std::deque<BtEvent> events;
	bool can = true, fresh = false, looking = false;
	int searches = 0, ons = 0, leaves = 0, stops = 0;
	std::string used;
	bool usable() const override { return can; }
	void look(bool on) override { looking = on; }
	void search() override { searches++; }
	void stop() override { stops++; }
	void setVolume(int v) override { s.volume = v; }
	void turnOn() override { ons++; s.starting = true; }
	void use(const BtDevice& d) override { used = d.mac; s.busy = d.mac; }
	void leave() override { leaves++; }
	bool poll(BtState& o) override { if (!fresh) return false; fresh = false; o = s; return true; }
	bool done(BtEvent& e) override { if (events.empty()) return false; e = events.front(); events.pop_front(); return true; }
	void devices(const std::string& lines) { s.devices = parseBtDevices(lines); fresh = true; }
};

// Each Wi-Fi network has its own speaker, and a speaker that is gone is not waited for
static void testNetworks()
{
	const std::string file = "/tmp/lot-radio-network-test-" + std::to_string(getpid()) + ".json";
	EQ(networkOf("bssid=1\nssid=My \\xc3\\xa9 net\nid=0\nwpa_state=COMPLETED\nip_address=1.2.3.4\n"), std::string("My \\xc3\\xa9 net"));
	EQ(networkOf("ssid=Home\nwpa_state=4WAY_HANDSHAKE\n"), std::string(""));
	EQ(networkOf(""), std::string(""));
	int64_t now = 1000;
	FakeOutputs out;
	FakeBluetooth bt;
	auto fresh = [&] { out = FakeOutputs(); auto s = std::make_unique<Sound>(out, file, &bt); s->start(); return s; };
	auto s = fresh();
	auto run = [&](int ms) { for (int i = 0; i < ms; i += 50) s->tick(now += 50); };
	auto pick = [&](const char* name) { s->open(); s->button(Btn::Up, now, false); s->button(Btn::Up, now, false); s->button(Btn::Down, now, false); s->button(Btn::A, now, false); run(50); out.answer({name}); run(50); s->button(Btn::A, now, false); run(50); };
	auto lose = [&](CastErr e) { out.cast = false; out.bad = e; run(50); };
	auto on = [&](const char* name) { return s->airplay() && s->there() && out.cast && s->name() == name; };
	auto off = [&] { return !s->airplay() && out.host.empty() && s->name() == "This device"; };
	auto wifi = [&](const char* name) { out.wifi = name; run(50); };

	// Gone: this device, said once, not looked for, not tried with the next stream or the next start
	run(50);
	pick("Living");
	CHECK(on("Living"));
	lose(CastErr::Lost);
	CHECK(off() && !out.moved && !out.looking && s->notice() == "Playing here: Living is not answering");
	s->again();
	CHECK(off());
	run(6000);
	s = fresh(); run(100);
	CHECK(off() && !out.chosen);
	pick("Living");
	lose(CastErr::Code);
	CHECK(off() && s->notice() == "Playing here: Living wants a code");

	// Another Wi-Fi: not tried there at all, at the start or while the app is open. Back on the first one it is
	pick("Living");
	s = fresh(); out.wifi = "";
	run(3000);
	CHECK(off() && !out.chosen);
	wifi("Cafe");
	CHECK(off() && !out.chosen && !out.looking);
	wifi("Home");
	CHECK(on("Living"));
	wifi("Cafe");
	CHECK(off() && out.moved && s->notice() == "Playing here: Living is on another Wi-Fi");
	// A choice there does not touch the one at home
	pick("Bar");
	CHECK(on("Bar"));
	wifi("Home");
	CHECK(on("Living"));
	wifi("Cafe");
	CHECK(on("Bar"));
	s->open(); s->button(Btn::Up, now, false); s->button(Btn::A, now, false);
	CHECK(off());
	wifi("Home"); CHECK(on("Living"));
	wifi("Cafe"); CHECK(off());
	wifi("Home");

	// Wi-Fi breaks off for a moment: here from now on, but the speaker is kept. Whichever is noticed first
	run(16000);
	wifi(""); CHECK(on("Living"));
	wifi("Home"); CHECK(on("Living"));
	for (bool wifiFirst : {true, false})
	{
		if (wifiFirst) wifi("");
		lose(CastErr::Lost);
		wifi("");
		CHECK(off());
		run(9000);
		wifi("Home");
		CHECK(off());
		run(9000);
		s = fresh(); run(100);
		CHECK(on("Living"));
		run(16000);			// no longer looked for
	}
	// Sleep: lost only because of it, so it is back, unless the user had chosen this device
	lose(CastErr::Lost);
	s->slept(); run(100);
	CHECK(on("Living"));
	run(16000);
	s->slept(); wifi("Cafe");
	CHECK(off());
	s->slept(); wifi("Home");
	CHECK(on("Living"));
	// Headphones that play are left alone after a sleep
	run(16000);
	s->slept(); wifi("Cafe");
	bt.s.audio = "AA:BB:CC:DD:EE:01"; bt.s.audioName = "XM4"; bt.fresh = true;
	run(100);
	s->slept(); wifi("Home");
	CHECK(!s->airplay() && s->name() == "XM4");
	bt.s.audio.clear(); bt.fresh = true;
	run(100);

	// At the start the address may have changed: a lost speaker is waited for until it is found or the search ends
	s = fresh(); run(100);
	CHECK(on("Living"));
	lose(CastErr::Lost);
	CHECK(s->airplay() && !s->there() && out.looking);
	out.answer({"Living"}); out.list[0].host = "10.0.0.200"; run(100);
	CHECK(on("Living") && out.host == "10.0.0.200" && !out.looking);
	s = fresh(); run(100);
	CHECK(out.host == "10.0.0.200");
	lose(CastErr::Lost);
	run(16000);
	CHECK(off() && !out.looking);
	run(6000);
	s = fresh(); run(100);
	CHECK(off());

	// Chosen before the network's name was known
	s = fresh(); out.wifi = ""; run(50);
	pick("Living");
	wifi("Home");
	CHECK(on("Living"));
	s = fresh(); run(100);
	CHECK(on("Living"));
	unlink(file.c_str());
}

static void testBlue()
{
	const std::string file = "/tmp/lot-radio-blue-test-" + std::to_string(getpid()) + ".json", a = "AA:BB:CC:DD:EE:01", b = "AA:BB:CC:DD:EE:02";
	using Page = Sound::Page;
	int64_t now = 1000;
	FakeOutputs out;
	FakeBluetooth bt;
	Sound s(out, file, &bt);
	int moves = 0;
	s.onMove = [&] { moves++; };
	auto run = [&] { s.tick(now += 50); s.tick(now += 50); };
	auto press = [&](std::initializer_list<Btn> v) { for (Btn x : v) s.button(x, now, false); };
	auto tap = [&](int x, int y) { s.touch(Touch::Down, x, y, now); s.touch(Touch::Up, x, y, now); };
	auto plays = [&](const std::string& mac, const std::string& name) { bt.s.busy.clear(); bt.s.audio = mac; bt.s.audioName = name; bt.fresh = true; };
	s.start();
	run();
	// It is off: asked first, and "Cancel" changes nothing
	s.open();
	press({Btn::Down, Btn::Down, Btn::Down, Btn::A});
	CHECK(s.page() == Page::BlueOn && s.cursor() == 2 && !bt.ons);
	press({Btn::B});
	CHECK(s.page() == Page::Output && s.cursor() == 2 && !bt.ons);
	press({Btn::A});
	tap(lay::soundNo.x + 5, lay::soundNo.y + 5);
	CHECK(s.page() == Page::Output && !bt.ons);
	press({Btn::A, Btn::A});
	run();
	CHECK(s.page() == Page::Blue && bt.ons == 1 && bt.looking);
	press({Btn::A});
	CHECK(!bt.searches);		// still turning on
	bt.s.starting = false; bt.s.on = false; bt.fresh = true;
	bt.events.push_back({BtErr::Off, ""});
	run();
	CHECK(s.page() == Page::Output && s.notice() == "Bluetooth didn't turn on" && !bt.looking);

	// On: the list, whose cursor waits at the top until the user moves
	bt.s.on = true; bt.fresh = true;
	run();
	press({Btn::Down, Btn::Down, Btn::A});
	run();
	CHECK(s.page() == Page::Blue && bt.looking);
	press({Btn::A});
	EQ(bt.searches, 1);
	bt.devices(b + "\t0\t0\tother\tZed\n");
	run();
	EQ(s.cursor(), 1);			// on the search row, where A was pressed
	press({Btn::Up});
	bt.devices(b + "\t0\t0\tother\tZed\n" + a + "\t1\t0\taudio\tXM4\n");
	run();
	EQ(s.cursor(), 1);			// still Zed
	press({Btn::A, Btn::Up, Btn::A});
	EQ(bt.used, b);				// one at a time
	bt.s.busy.clear(); bt.fresh = true;
	bt.events.push_back({BtErr::Pair, "Zed"});
	run();
	CHECK(s.page() == Page::Blue && s.notice() == "Can't pair with Zed. Is it in pairing mode?");
	// A row that moves away under the finger is not chosen
	bt.used.clear();
	s.touch(Touch::Down, 100, lay::blueList.y + 20, now);
	bt.devices(b + "\t1\t0\taudio\tAlto\n" + a + "\t1\t0\taudio\tXM4\n");
	run();
	s.touch(Touch::Up, 100, lay::blueList.y + 20, now);
	CHECK(bt.used.empty());
	bt.devices(a + "\t1\t0\taudio\tXM4\n");
	run();
	tap(100, lay::blueList.y + 20);
	EQ(bt.used, a);
	moves = 0;
	plays(a, "XM4");
	bt.events.push_back({BtErr::None, "XM4"});
	run();
	CHECK(s.page() == Page::Shut && s.name() == "XM4" && s.onBlue() && s.notice() == "Playing on XM4" && moves == 1 && !out.chosen && !bt.looking);

	// It has a volume of its own; the AirPlay speaker's stays as it was
	s.open();
	CHECK(s.cursor() == 2 && !s.hasVolume());		// not known yet
	bt.s.volume = 24; bt.fresh = true;
	run();
	press({Btn::Right});
	CHECK(bt.s.volume == 29 && s.volume() == 29 && out.level == 30);
	tap(lay::quieter.x + 5, lay::quieter.y + 5);
	CHECK(s.volume() == 24);
	out.cast = false;
	s.volumeKey(1, now, 50);
	CHECK(s.volume() == 50 && s.notice() == "XM4  50%");

	// Another one while this one plays: asked first
	bt.used.clear();
	bt.devices(a + "\t1\t1\taudio\tXM4\n" + b + "\t0\t0\tother\tZed\n");
	run();
	press({Btn::A, Btn::Down, Btn::A});
	CHECK(s.page() == Page::BlueSwap && s.picking().name == "Zed");
	press({Btn::B});
	CHECK(s.page() == Page::Blue && s.cursor() == 1 && bt.used.empty());
	press({Btn::A, Btn::A});
	CHECK(s.page() == Page::Blue && bt.used == b && s.bluetooth().busy == b);
	press({Btn::Up, Btn::A});
	CHECK(!bt.stops);			// another row does nothing meanwhile
	press({Btn::Down, Btn::A, Btn::A});
	CHECK(bt.stops == 1 && s.bluetooth().stopping);		// its own row gives up, once
	bt.events.push_back({BtErr::Stopped, ""});
	bt.s.busy.clear(); bt.fresh = true;
	run();
	CHECK(s.notice() == "Canceled" && s.page() == Page::Blue);
	press({Btn::B, Btn::B});
	CHECK(s.page() == Page::Shut);

	// To an AirPlay speaker and back: it is left only once the headphones play
	s.open();
	press({Btn::Up, Btn::A});
	run();
	out.answer({"Office"});
	run();
	press({Btn::A});
	CHECK(s.there() && out.cast && !s.onBlue() && s.volume() == 30 && s.name() == "Office");
	s.open();
	CHECK(s.cursor() == 1);
	press({Btn::Down, Btn::A});
	run();
	press({Btn::A});
	CHECK(bt.used == a && out.cast);
	plays(a, "XM4");
	bt.events.push_back({BtErr::None, "XM4"});
	run();
	CHECK(!out.cast && out.moved && !s.airplay() && s.name() == "XM4");

	// Lost by itself: said. Sent back by the user: only that
	plays("", "");
	run();
	CHECK(s.notice() == "XM4 disconnected" && s.name() == "This device");
	plays(a, "XM4");
	run();
	s.open();
	press({Btn::Up, Btn::Up, Btn::A});
	CHECK(bt.leaves == 1 && s.page() == Page::Shut);
	plays("", "");
	run();
	EQ(s.notice(), std::string("Disconnecting XM4..."));

	// Turned off in Settings while the list is open
	s.open();
	press({Btn::Down, Btn::Down, Btn::A});
	run();
	CHECK(s.page() == Page::Blue);
	bt.s.on = false; bt.fresh = true;
	run();
	CHECK(s.page() == Page::Output);

	// Without the AirPlay sender there are two rows; without BananaOS's script there is no Bluetooth
	out.can = false;
	FakeBluetooth two;
	Sound t(out, file, &two);
	t.start();
	CHECK(t.usable() && t.outs().size() == 2 && t.outs()[1] == Sound::Out::Blue && !t.airplay());
	two.can = false;
	CHECK(!t.usable());
	unlink(file.c_str());
}

int main()
{
	testMdns();
	testSound();
	testBluetoothTexts();
	testBlue();
	testNetworks();
	printf(bad ? "%d failed\n" : "sound-test ok\n", bad);
	return bad != 0;
}
