// The keyboard on the bottom screen: which key is where, and how the arrows move over it
#pragma once
#include "core/input.h"

namespace ba
{
	struct KeyPad
	{
		static constexpr int Rows = 5, Cols = 20;		// columns are half a key wide
		enum { Space = ' ', Delete = 8, Go = 13 };
		int row = 2, col = 1;

		static int at(int row, int col)
		{
			static const char* const chars[] = {"11223344556677889900", "qqwweerrttyyuuiioopp", "aaassddffgghhjjkklll", "'''zzxxccvvbbnnmm<<<", "&&--         ..>>>>>"};
			char k = chars[row][col];
			return k == ' ' ? (int)Space : k == '<' ? (int)Delete : k == '>' ? (int)Go : (int)k;
		}
		int key() const { return at(row, col); }
		bool move(Btn b)		// false: not an arrow
		{
			if (b == Btn::Up) row = (row + Rows - 1) % Rows;
			else if (b == Btn::Down) row = (row + 1) % Rows;
			else if (b == Btn::Left || b == Btn::Right)
			{
				// A key is one step, however wide. The middle of it decides which key is above and below
				int k = key(), d = b == Btn::Left ? Cols - 1 : 1, from, to;
				do col = (col + d) % Cols; while (key() == k);
				k = key();
				for (from = col; from > 0 && at(row, from - 1) == k;) from--;
				for (to = col; to < Cols - 1 && at(row, to + 1) == k;) to++;
				col = (from + to) / 2;
			}
			else return false;
			return true;
		}
	};
}
