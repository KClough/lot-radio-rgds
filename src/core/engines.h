// The programs that can draw the visuals: MilkDrop and Jeff Minter's light synths. Only their names and files; no drawing
#pragma once
#include <string>

namespace ba
{
	enum class Engine { MilkDrop, Vlm, Vlm2, Neon, Psychedelia, Colourspace, ColourspaceST, TripATron, All };
	constexpr int Engines = 8;		// without All
	struct EngineInfo { const char *id, *title, *brief, *about, *file, *what; };		// file: what somebody has to own for it, and what that is
	inline const EngineInfo& info(Engine e)
	{
		static const EngineInfo i[] = {
			{"milkdrop", "MilkDrop", "MilkDrop", "Presets by many people, 2001 on", nullptr, nullptr},
			{"vlm", "Virtual Light Machine", "VLM", "Jeff Minter, Atari Jaguar CD, 1995", nullptr, nullptr},
			{"vlm2", "VLM-2", "VLM-2", "Jeff Minter, Nuon DVD players, 2000", "nuon.zip", "the firmware of the Samsung DVD-N501 player"},
			{"neon", "Neon", "Neon", "Jeff Minter and Ivan Zorzin, Xbox 360, 2005", "dash.xex", "the Xbox 360's dashboard, version 2.0.1888"},
			{"psychedelia", "Psychedelia", "Psychedelia", "Jeff Minter, Commodore 64, 1984", nullptr, nullptr},
			{"colourspace", "Colourspace", "Colourspace", "Jeff Minter, Atari 800, 1985", nullptr, nullptr},
			{"colourspaceST", "Colourspace ST", "Colourspace ST", "Jeff Minter, Atari ST, 1986", nullptr, nullptr},
			{"tripATron", "Trip-A-Tron", "Trip-A-Tron", "Jeff Minter, Atari ST, 1988", nullptr, nullptr},
			{"all", "All", "All", "Changes between the engines as it likes", nullptr, nullptr}};
		return i[(int)e];
	}
	inline Engine engineOf(const std::string& id)		// All when there is none with that name
	{
		for (int i = 0; i < Engines; i++) if (id == info((Engine)i).id) return (Engine)i;
		return Engine::All;
	}
}
