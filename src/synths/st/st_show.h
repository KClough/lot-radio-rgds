// The two light synths for the Atari ST, in the ST of st_machine.h. After cspace.cpp and tripatron.cpp of the Lightsynth Collection (jedeyesniv-art, MIT-0)
#pragma once
#include "old_show.h"

namespace st {

/// From the disk picture (.msa) of Colourspace ST, 1986. Null and why when it is not right
std::unique_ptr<old::Show> ColourspaceSt(const std::vector<uint8_t> &disk, std::string *why);
/// From TRIP1.TOS, the program that puts Trip-A-Tron (1988) on a disk
std::unique_ptr<old::Show> TripATron(const std::vector<uint8_t> &installer, std::string *why);

}  // namespace st
