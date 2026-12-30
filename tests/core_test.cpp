// Reading what the site sends, picking the quality, and the small text helpers.
#include "core/accent.h"
#include "core/library.h"
#include "core/text.h"
#include <sys/stat.h>
#include <unistd.h>
#include "core/index.h"
#include "core/lot.h"
#include "core/stream.h"
#include "player/ear.h"
#include <cstdio>
#include <cstdlib>

using namespace ba;
static int bad = 0;
#define CHECK(x) do { if (!(x)) { printf("line %d: %s\n", __LINE__, #x); bad++; } } while (0)

int main()
{
	std::string quality = "#EXTM3U\n#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID=\"g\",NAME=\"b\",URI=\"b/i.m3u8\"\n#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID=\"g\",NAME=\"a\",DEFAULT=YES,URI=\"a/i.m3u8\"\n"
		"#EXT-X-STREAM-INF:BANDWIDTH=1,RESOLUTION=854x480,AUDIO=\"g\"\nv/i.m3u8\n";
	CHECK(soundOnlyUrl(quality, "https://x/y/i.m3u8") == "https://x/y/a/i.m3u8");
	CHECK(soundOnlyUrl("#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=1,RESOLUTION=854x480\nv/i.m3u8\n", "https://x/y/i.m3u8").empty());

	// The visuals hear the newest sound, or what was handed over some time ago
	Ear ear;
	std::vector<int16_t> block(960), got;		// 10 ms
	auto play = [&](int from, int n) { for (int i = from; i < from + n; i++) { std::fill(block.begin(), block.end(), (int16_t)i); ear.hear(block.data(), 480); } };
	play(1, 3);
	ear.heard(got);
	CHECK(got.empty());			// nobody listens
	ear.listen(true);
	play(1, 3);
	ear.heard(got);
	CHECK(got.size() == 3 * 960 && got.front() == 1 && got.back() == 3);
	ear.setDelay(2.5);
	play(1, 250);
	ear.heard(got);
	CHECK(got.empty());
	play(251, 2);
	ear.heard(got);
	CHECK(got.size() == 2 * 960 && got.front() == 1 && got.back() == 2);

	// Row 2 is a long text without a line break after it, with something in it that looks like row 1
	std::string body = "0:{\"a\":\"$@1\"}\n2:Tc,ab\n1:{\"x\"}\n\n1:{\"total\":2,\"pages\":{\"next\":\"cur\"},\"items\":["
		"{\"sys\":{\"id\":\"s1\"},\"title\":\"\xE2\x99\xBB\xEF\xB8\x8F \xF0\x9F\x8E\xA7 $$  Night\",\"slug\":\"2026-12-23-2200\",\"startTimestamp\":\"2026-12-24T03:00:10.000Z\",\"endTimestamp\":\"2026-12-24T05:00:10.000Z\","
		"\"transcodedFile\":{\"hls\":\"https://a/b.m3u8\"},\"tracklist\":[{\"timestamp\":\"2026-12-24T03:10:10.000Z\",\"artist\":\"B\",\"title\":\"two\"},{\"timestamp\":\"2026-12-24T03:00:00.000Z\",\"artist\":\"\",\"title\":\"one\"}],"
		"\"genres\":{\"items\":[{\"name\":\"Soul\"},{\"name\":\"House\"}]},\"location\":null},"
		"{\"sys\":{\"id\":\"s2\"},\"title\":null,\"show\":{\"name\":\"Show\"},\"slug\":\"x\",\"transcodedFile\":null,\"tracklist\":null}]}\n";
	SetPage p;
	CHECK(readSets(body, p));
	CHECK(p.total == 2 && p.next == "cur" && p.sets.size() == 2);
	if (p.sets.size() == 2)
	{
		const Set& s = p.sets[0];
		CHECK(s.title == "\xE2\x99\xBB $$ Night" && s.when == "Dec 23, 2026, 10 PM" && s.length == 7200 && s.genres == "Soul, House");
		CHECK(s.tracks.size() == 2 && s.tracks[0].title == "one" && s.tracks[0].at == 0 && s.tracks[1].at == 600);
		CHECK(p.sets[1].title == "Show" && p.sets[1].url.empty() && p.sets[1].when.empty() && p.sets[1].showKey == "Show" && s.show.empty());
	}
	CHECK(!readSets("Server action not found.", p) && !readSets("1:E{\"digest\":\"1\"}\n", p) && !readSets("", p) && !readSets("2:Tffff,ab", p));

	Live l;
	CHECK(readLive("0:{}\n1:[{\"src\":[{\"src\":\"https://x/live.m3u8\"}],\"schedule\":[{\"summary\":\"B\",\"start\":\"2026-12-25T10:00:00-05:00\",\"end\":\"2026-12-25T11:30:00-05:00\"},{\"summary\":\"A\",\"start\":\"2026-12-25T00:00:00-05:00\",\"end\":\"2026-12-26T00:00:00-05:00\"}]}]", l));
	CHECK(l.url == "https://x/live.m3u8" && l.slots.size() == 2 && l.slots[0].name == "A" && l.slots[0].when == "All day" && l.slots[1].when == "10 AM - 11:30 AM");
	CHECK(parseTime("2026-12-25T10:00:00-05:00") == parseTime("2026-12-25T15:00:00.000Z") && parseTime("1970-01-02T00:00:00Z") == 86400 && !parseTime("no"));

	std::string js = "x=(0,a.createServerReference)(\"0011223344556677889900112233\",a.callServer,void 0,a.findSourceMapURL,\"getShows\"),y=(0,a.createServerReference)(\"40bcf0c84ba7c4f8ba734ee89e00\",a.callServer,void 0,a.findSourceMapURL,\"getEpisodes\");";
	CHECK(findAction(js, "getEpisodes") == "40bcf0c84ba7c4f8ba734ee89e00" && findAction(js, "nothing").empty());
	CHECK(scriptPaths("<script src=\"/_next/static/a.js\"></script><img src=\"/x.png\"><script src=\"/_next/static/a.js\"></script><script src=\"/_next/static/b.js?d=1\">").size() == 2);

	std::string m = "#EXTM3U\n#EXT-X-MEDIA:TYPE=AUDIO,URI=\"a.m3u8\"\n#EXT-X-STREAM-INF:RESOLUTION=1920x1080\nv1080.m3u8\n\n#EXT-X-STREAM-INF:RESOLUTION=854x480\nv480.m3u8\n#EXT-X-STREAM-INF:CODECS=\"mp4a\"\na.m3u8\n";
	std::string f = onlyVariant(m, 720);
	CHECK(f == "#EXTM3U\n#EXT-X-MEDIA:TYPE=AUDIO,URI=\"a.m3u8\"\n#EXT-X-STREAM-INF:RESOLUTION=854x480\nv480.m3u8\n");
	CHECK(onlyVariant(m, 240).find("v480") != std::string::npos && onlyVariant(m, 1080).find("v1080") != std::string::npos);

	CHECK(clockText(3723) == "1:02:03" && clockText(245) == "4:05" && lengthText(6900) == "1 h 55 min" && lengthText(7200) == "2 h" && lengthText(20).empty());
	CHECK(hourText(0, 0) == "12 AM" && hourText(13, 5) == "1:05 PM");
	NamePage np;
	CHECK(readNames("1:{\"total\":3,\"items\":[{\"name\":\" buttechno\",\"thisIsAResident\":true,\"genres\":{\"items\":[{\"name\":\"Techno\"}]}},{\"name\":\"$$ha\"},{\"name\":null}]}\n", np));
	CHECK(np.total == 3 && np.names.size() == 2 && np.names[0].key == " buttechno" && np.names[0].name == "buttechno" && np.names[0].note == "Resident · Techno" && np.names[1].key == "$ha");
	NamePage nc;
	CHECK(readCounts("1:{\"The yokubari Show\":16,\"Zed\":2}\n", nc) && nc.names.size() == 2 && nc.names[0].sets == 16);
	std::vector<Name> list;
	mergeNames(list, {{"The Yokubari show", "The Yokubari show", "x", 0}, {"????", "????", "", 0}, {"120 Radio", "120 Radio", "", 0}, {".Freq", ".Freq", "", 0}});
	mergeNames(list, nc.names);
	CHECK(list.size() == 5 && list[0].name == "????" && list[1].name == "120 Radio" && list[2].name == ".Freq" && list[3].key == "The yokubari Show" && list[3].sets == 16 && list[3].note == "x" && list[4].name == "Zed");
	CHECK(letterOf(".Freq") == 6 && letterOf("9x") == 0 && letterOf("") == 0 && dayText("2026-12-25") == "Fri, Dec 25, 2026" && dayText("x").empty());
	CHECK(plainText("a &amp; b<br><br><a href=\"https://x\">https://x</a><p>$5 c</p>") == "a & b\n$5 c");
	Live lv;
	CHECK(readLive("2:T5,he\nyo1:[{\"src\":[{\"src\":\"https://x/l\"}],\"schedule\":[{\"summary\":\"B\",\"description\":\"$2\",\"start\":\"2026-07-01T10:00:00-04:00\",\"end\":\"2026-07-01T11:00:00-04:00\"}]}]", lv));
	CHECK(lv.slots.size() == 1 && lv.slots[0].about == "he\nyo" && lv.slots[0].day == "2026-07-01" && lv.slots[0].offset == -4 * 3600);
	std::string ask;
	for (char c : setsRequest("", true, 16, Kind::Artist, "$x")) if (c > ' ') ask += c;
	CHECK(ask == "[{\"limit\":16,\"order\":\"date:desc\",\"filters\":{\"artists\":[\"$$x\"]},\"staffChoice\":false}]");
	ask.clear();
	for (char c : setsRequest("c", false, 16, Kind::Show, "x", true)) if (c > ' ') ask += c;
	CHECK(ask == "[{\"limit\":16,\"cursor\":\"c\",\"order\":\"date:asc\",\"filters\":{\"shows\":[\"x\"]},\"staffChoice\":true}]");
	// Shows with staff picks: counted over two pages, kept for a day, and in order next to the list of all shows
	Set zed, freq, none;
	zed.show = zed.showKey = "Zed"; freq.show = "Freq"; freq.showKey = "$Freq";
	std::vector<Name> picked, kept, inOrder;
	countPicks(picked, {zed, none, freq});
	countPicks(picked, {zed});
	CHECK(picked.size() == 2 && picked[0].key == "Zed" && picked[0].picks == 2 && picked[1].key == "$Freq" && picked[1].picks == 1);
	std::string keptText = picksText(picked, 1798300000);
	CHECK(readPicks(keptText, 1798300000 + 86399, kept) && kept.size() == 2 && kept[0].picks == 2 && kept[1].name == "Freq" && kept[1].key == "$Freq" && !kept[1].sets);
	CHECK(!readPicks(keptText, 1798300000 + 86400, kept) && !readPicks(keptText, 1798299999, kept) && !readPicks("", 1798300000, kept) && !readPicks(keptText.substr(0, 40), 1798300000, kept));
	mergeNames(inOrder, picked);
	CHECK(inOrder.size() == 2 && inOrder[0].name == "Freq" && inOrder[1].picks == 2);
	// The index of names: counted from the sets, with the spelling that the filter wants
	CHECK(plain("\u0101bnam\u0101 \u00d6X") == "abnama ox" && letterOf("\u00c2san") == 1 && letterOf("\u1228 (Rachel)") == 18);
	{
		auto set = [](const char* id, const char* show, std::vector<std::string> who, int64_t at) { Set s; s.id = id; s.showKey = show; s.artistKeys = who; s.start = at; return s; };
		SetPage p1, p2, p3;
		p1.sets = {set("c", "Zed", {"Juan MacLean ", "\u0101b"}, 3000), set("b", "Zed", {"Juan MacLean ", "Juan MacLean "}, 2000)};
		p1.next = "x";
		p2.sets = {set("b", "Zed", {"Juan MacLean "}, 2000), set("a", "", {"Bo"}, 1000)};
		Counting first(Index(), 1e9);
		CHECK(first.anew() && first.add(p1) && !first.add(p2));
		first.notes(Kind::Artist, {{"Bo", "Bo", "Resident", 0}, {"Nobody", "Nobody", "x", 0}});
		Index i = first.done(1e9), j;
		CHECK(first.added() == 3 && i.names[0].size() == 1 && i.names[0][0].sets == 2 && i.names[1].size() == 3);
		CHECK(j.parse(i.text()) && j.read == 1e9 && j.from == 1000 && j.seen.size() == 3 && j.names[1][0].name == "\u0101b" && j.names[1][1].note == "Resident" && j.names[1][2].key == "Juan MacLean " && j.names[1][2].name == "Juan MacLean" && j.names[1][2].sets == 2);
		CHECK(j.exact(Kind::Artist, {"juan maclean", "juan maclean", "", 0}) == &j.names[1][2] && !j.exact(Kind::Show, {"Bo", "Bo", "", 0}));
		// Later: one new set, one that came late, and then only what is known
		p3.sets = {set("d", "New", {"Bo"}, 4000), set("c", "Zed", {}, 3000), set("late", "Zed", {}, 2500), set("b", "Zed", {}, 2000), set("a", "", {}, 1000), set("old", "Zed", {}, 900)};
		p3.next = "y";
		Counting next(j, 1e9 + 7 * 3600);
		CHECK(!next.anew() && !next.add(p3));
		Index k = next.done(1e9 + 7 * 3600);
		CHECK(next.added() == 2 && k.names[0].size() == 2 && k.names[0][0].name == "New" && k.names[0][1].sets == 3 && k.names[1][1].sets == 2 && k.full == 1e9);
		CHECK(Counting(k, 1e9 + 31 * 86400).anew() && !j.parse("{}") && !j.parse(""));
	}
	SetPage sp;
	CHECK(readSets("1:{\"total\":1,\"items\":[{\"sys\":{\"id\":\"a\"},\"show\":{\"name\":\"$$S\",\"artists\":{\"items\":[{\"name\":\"Q \"}]}},\"startTimestamp\":\"2026-12-24T03:15:10.000Z\"}]}", sp) && sp.sets[0].artistKeys == std::vector<std::string>{"Q "} && sp.sets[0].start == 1798082110 && sp.sets[0].showKey == "$S");
	CHECK(readSets("1:{\"total\":3,\"limit\":1,\"skip\":1,\"items\":[{\"sys\":{\"id\":\"a\"},\"title\":\"T\"}]}", sp) && sp.next == "2");
	CHECK(readSets("1:{\"total\":2,\"limit\":1,\"skip\":1,\"items\":[{\"sys\":{\"id\":\"a\"},\"title\":\"T\"}]}", sp) && sp.next.empty());
	CHECK(readSets("1:{\"total\":2000,\"limit\":1,\"skip\":1000,\"items\":[]}", sp) && sp.next.empty());
	CHECK(readSets("1:{\"total\":1,\"items\":[{\"sys\":{\"id\":\"a\"},\"title\":\"T\",\"transcodedFile\":{\"hls\":\"https://link.storjshare.io/raw/jwsq4n44ptribk3anha5no2akolq/thelot-archive/episodes/a/hls/index.m3u8\"}}]}", sp) && sp.sets.back().url == "https://cdn.thelotradio.com/episodes/a/hls/index.m3u8");
	ask.clear();
	for (char c : setsRequest("16", true, 16, Kind::Search, "it's")) if (c > ' ') ask += c;
	CHECK(ask == "[{\"limit\":16,\"skip\":16,\"q\":\"it's\"}]");
	auto put = [](const char* path, const std::string& t) { FILE* f = fopen(path, "w"); if (f) { fputs(t.c_str(), f); fclose(f); } };
	std::string dir = "/tmp/lot-radio-core-test-" + std::to_string(getpid());
	mkdir(dir.c_str(), 0755); mkdir((dir + "/themes").c_str(), 0755);
	std::string conf = dir + "/settings.conf", ocean = dir + "/themes/ocean.json";
	CHECK(readAccent(conf, dir).color == 0xF0B429);
	put(conf.c_str(), "# accent: x\naccent = blue\ntheme = dark\n");
	CHECK(readAccent(conf, dir).color == 0x4A9FE0);
	put(conf.c_str(), "theme = user:ocean\r\naccent = blue\naccent_text = light\n");
	CHECK(readAccent(conf, dir).color == 0x4A9FE0);
	put(ocean.c_str(), "\n{ // a \"note\"\n \"u\": \"a//b\", /* x */ \"accent\": \"#3cc6e8\" }");
	CHECK(readAccent(conf, dir).color == 0x3CC6E8 && readAccent(conf, dir).ink == 0);		// white can't be read on it
	put(ocean.c_str(), "{\"accent\": \"#1040a0\"}");
	CHECK(readAccent(conf, dir).ink == 0xFFFFFF);
	put(conf.c_str(), "theme = user:ocean\naccent_text = dark\n");
	CHECK(readAccent(conf, dir).ink == 0xFFFFFF);
	put(ocean.c_str(), "{\"accent\": \"#777777\"}");		// only black reads on it
	CHECK(readAccent(conf, dir).ink == 0);
	put(ocean.c_str(), "{\"accent\": \"#3cc6e8\"}");
	CHECK(readAccent(conf, dir).ink == 0x17161C);
	put(conf.c_str(), "theme = user:ocean\r\naccent = blue\naccent_text = light\n");
	put(ocean.c_str(), "{\"accent\": {\"base\": \"#123\"}, \"accents\": {\"red\": \"#ffffff\"}}");
	CHECK(readAccent(conf, dir).color == 0x112233);
	put(ocean.c_str(), "{\"accent\": \"#12345\", broken");
	CHECK(readAccent(conf, dir).color == 0x4A9FE0);
	remove(conf.c_str()); remove(ocean.c_str()); rmdir((dir + "/themes").c_str()); rmdir(dir.c_str());
	CHECK(upper('a') == 'A' && upper(0xE9) == 0xC9 && upper(0xF7) == 0xF7 && upper(0x142) == 0x141 && upper(0x17E) == 0x17D && upper(0x101) == 0x100 && upper(0x100) == 0x100 && upper(0x436) == 0x416 && upper(0x451) == 0x401 && upper(0xDF) == 0xDF);

	// What the listener keeps
	char keep[] = "/tmp/lot-keepXXXXXX";
	CHECK(mkdtemp(keep));
	std::string lib = std::string(keep) + "/library.json", spot = std::string(keep) + "/place.json";
	auto make = [](const std::string& id) { Set s; s.id = id; s.title = "T \"" + id + "\""; s.url = "https://a/" + id; s.length = 3600; s.show = s.showKey = "Show"; s.tracks = {{60, "one", "A"}, {600, "two", ""}}; return s; };
	{
		Library l(keep);
		CHECK(l.recent.empty() && !l.unfinished() && l.resumeAt("a") == 0);
		l.heard(make("a"), 100, 3600, 1798300000);
		l.heard(make("b"), 200, 3600, 1798300100);
		l.heard(make("b"), 900, 3600, 1798300200);
		l.savePlace();
		CHECK(l.recent.size() == 2 && l.recent[0].set.id == "b" && l.unfinished()->set.id == "b");
		l.toggle(make("a")); l.toggle(make("b"));
		l.toggle(Kind::Show, {"Zed", "Zed", "", 3}); l.toggle(Kind::Show, {"alpha", "alpha", "x", 0}); l.toggle(Kind::Artist, {"$x", "$x", "", 0});
	}
	{
		Library l(keep);
		CHECK(l.recent.size() == 2 && l.resumeAt("b") == 895 && l.resumeAt("a") == 95 && l.recent[0].at == 1798300200 && l.recent[1].set.tracks.size() == 2 && l.recent[1].set.tracks[1].at == 600);
		CHECK(l.sets.size() == 2 && l.sets[0].item.id == "b" && l.sets[0].item.title == "T \"b\"" && l.sets[0].item.showKey == "Show");
		CHECK(l.shows.size() == 2 && l.shows[0].item.name == "alpha" && l.shows[1].item.sets == 3 && l.has(Kind::Artist, "$x") && !l.has(Kind::Show, "$x"));
		l.heard(make("a"), 3500, 3600, 1798300300);		// two minutes from the end: heard
		CHECK(l.recent[0].set.id == "a" && l.recent[0].done && l.resumeAt("a") == 0 && l.unfinished()->set.id == "b");
		l.heard(make("a"), 1000, 3600, 1798300400);		// and back again
		CHECK(!l.recent[0].done && l.resumeAt("a") == 995);
		l.remove("a"); l.flush();
		CHECK(l.recent.size() == 2 && !l.find("a") && l.unfinished()->set.id == "b" && Library(keep).recent.size() == 1);
		l.putBack("a"); l.flush();
		CHECK(l.resumeAt("a") == 995 && Library(keep).recent.size() == 2);
		l.setAside(); l.flush();		// off the bar on Live, but not out of Recent, also after a restart
		CHECK(!l.unfinished() && l.recent.size() == 2 && l.resumeAt("a") == 995 && !Library(keep).unfinished() && Library(keep).resumeAt("a") == 995);
		l.heard(make("a"), 1010, 3600, 1798300500); l.flush();		// heard again: offered again, and only this one
		CHECK(l.unfinished()->set.id == "a" && Library(keep).unfinished()->set.id == "a");
		l.remove("a"); CHECK(!l.unfinished()); l.putBack("a");
		l.finished("b");
		l.toggle(make("b"));
		CHECK(!l.has("b") && l.sets.size() == 2);
		l.tidy();
		CHECK(l.sets.size() == 1 && l.recent.size() == 2);
		for (int i = 0; i < 120; i++) l.heard(make("n" + std::to_string(i)), 70, 3600, 1798300500 + i);
		CHECK((int)l.recent.size() == Library::Most && l.recent[0].set.id == "n119");
		l.clear(); l.flush();
		Library again(keep);
		CHECK(again.recent.empty() && again.sets.size() == 1 && again.shows.size() == 2);
	}
	CHECK(Library::nearEnd(3481, 3600) && !Library::nearEnd(3479, 3600) && !Library::nearEnd(500, 600) && !Library::nearEnd(5, 0));
	put(lib.c_str(), "{\"sets\": [ broken");
	CHECK(Library(keep).sets.empty() && !access((lib + ".bad").c_str(), F_OK));		// kept, not overwritten
	// The power went while the new file was taking the name; and before the new file was complete
	{ Library l(keep); l.toggle(make("a")); }
	CHECK(access((lib + ".new").c_str(), F_OK) && !rename(lib.c_str(), (lib + ".new").c_str()));
	CHECK(Library(keep).has("a") && !access(lib.c_str(), F_OK) && access((lib + ".new").c_str(), F_OK));
	put((lib + ".new").c_str(), "{\"sets\": [");
	CHECK(Library(keep).has("a"));
	{ Library l(keep); for (int i = 0; i < 201; i++) l.toggle(make("z")); }		// the last change wins, also when it is closed at once
	CHECK(Library(keep).has("z") && Library(keep).has("a") && access((lib + ".new").c_str(), F_OK));
	remove(lib.c_str()); remove((lib + ".bad").c_str()); remove(spot.c_str());
	CHECK(!rmdir(keep));
	printf(bad ? "%d failed\n" : "core-test ok\n", bad);
	return bad != 0;
}
