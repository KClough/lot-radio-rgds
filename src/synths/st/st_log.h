// Tests: what the machine and the player do
#pragma once
#include <cstdio>
namespace st { extern bool g_loud; }
#define LOG(...) do { if (st::g_loud) { std::printf(__VA_ARGS__); std::putchar('\n'); } } while (0)
