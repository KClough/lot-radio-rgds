#include "accent.h"
#include "json.h"
#include "text.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iterator>

namespace ba
{
	namespace
	{
		bool readFile(const std::string& path, std::string& out)
		{
			std::ifstream f(path, std::ios::binary);
			if (!f) return false;
			out.assign(std::istreambuf_iterator<char>(f), {});
			return out.size() < (1 << 20);
		}

		// Theme files are JSON with comments
		std::string withoutComments(const std::string& s)
		{
			std::string out;
			bool quoted = false;
			for (size_t i = 0; i < s.size(); i++)
			{
				if (quoted)
				{
					out += s[i];
					if (s[i] == '\\' && i + 1 < s.size()) out += s[++i];
					else if (s[i] == '"') quoted = false;
				}
				else if (s.compare(i, 2, "//") == 0) { while (i + 1 < s.size() && s[i + 1] != '\n') i++; }
				else if (s.compare(i, 2, "/*") == 0) { size_t e = s.find("*/", i + 2); if (e == std::string::npos) break; i = e + 1; }
				else { quoted = s[i] == '"'; out += s[i]; }
			}
			return out;
		}

		// "#3cc6e8", "#3ce", "#3cc6e8ff" or one of BananaOS's names
		bool color(const std::string& s, uint32_t& out)
		{
			static const std::pair<const char*, uint32_t> names[] = {{"yellow", 0xF0B429}, {"orange", 0xF0832C}, {"blue", 0x4A9FE0},
				{"red", 0xE8574D}, {"green", 0x56BF6B}, {"purple", 0xA07AE6}, {"pink", 0xEC6FA8}};
			for (auto& n : names) if (s == n.first) { out = n.second; return true; }
			if (s.empty() || s[0] != '#' || s.find_first_not_of("0123456789abcdefABCDEF", 1) != std::string::npos) return false;
			std::string h = s.substr(1);
			if (h.size() == 3) h = {h[0], h[0], h[1], h[1], h[2], h[2]};
			if (h.size() != 6 && h.size() != 8) return false;
			out = (uint32_t)strtoul(h.substr(0, 6).c_str(), nullptr, 16);
			return true;
		}

		double light(uint32_t c)
		{
			auto part = [&](int shift) { double x = (c >> shift & 255) / 255.0; return x <= 0.03928 ? x / 12.92 : std::pow((x + 0.055) / 1.055, 2.4); };
			return 0.2126 * part(16) + 0.7152 * part(8) + 0.0722 * part(0);
		}

		double contrast(uint32_t a, uint32_t b)
		{
			double x = light(a), y = light(b);
			return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
		}
	}

	Accent readAccent(const std::string& settings, const std::string& systemThemes)
	{
		Accent out;
		std::string text, name, theme, ink;
		if (readFile(settings, text))
			for (size_t p = 0; p < text.size();)
			{
				size_t e = std::min(text.size(), text.find('\n', p));
				std::string line = text.substr(p, e - p);
				p = e + 1;
				size_t eq = line.find('=');
				if (eq == std::string::npos) continue;
				std::string key = trim(line.substr(0, eq)), value = trim(line.substr(eq + 1));
				if (key == "accent") name = value;
				else if (key == "theme") theme = value;
				else if (key == "accent_text") ink = value;
			}
		color(name, out.color);

		std::string file, own = settings.substr(0, settings.rfind('/') + 1) + "themes/";
		bool found = false;
		if (startsWith(theme, "user:"))
		{
			std::string f = theme.substr(5) + ".json";
			found = readFile(own + f, file) || readFile(systemThemes + "/" + f, file);
		}
		else if (startsWith(theme, "file:")) found = readFile(theme.substr(5), file);
		Json j;
		if (found && Json::parse(withoutComments(file), j))
		{
			const Json& a = j["accent"];
			color(a.type == Json::Object ? a["base"].str() : a.str(), out.color);
			color(j["accents"][name.empty() ? "yellow" : name.c_str()].str(), out.color);
		}

		const uint32_t dark = 0x17161C, white = 0xFFFFFF;
		out.ink = ink == "dark" ? dark : ink == "light" ? white : contrast(out.color, dark) >= contrast(out.color, white) ? dark : white;
		// A text color that was forced, or a middle grey, can be hard to read. Black or white always reaches 4.5:1
		if (contrast(out.color, out.ink) < 4.5) out.ink = contrast(out.color, 0) > contrast(out.color, white) ? 0 : white;
		return out;
	}
}
