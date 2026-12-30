// The 6502 of the Commodore 64 and the Atari 800, written for this app. An interpreter for all documented instructions, with their cycles. The machine it
// runs in is a class with Read(address) and Write(address, value); it may also stop the processor at an address and do the work of a ROM routine itself
#pragma once
#include <cstdint>

namespace mos {

enum : uint8_t { kC = 1, kZ = 2, kI = 4, kD = 8, kB = 16, kOne = 32, kV = 64, kN = 128 };

struct Cpu {
  uint8_t a = 0, x = 0, y = 0, s = 0xFF, p = kOne | kI;
  uint16_t pc = 0;
  int unknown = 0; // instructions that the 6502's book does not have: none in the programs that run here

  template <class M> void Push(M &m, uint8_t v) { m.Write(0x100 | s--, v); }
  template <class M> uint8_t Pull(M &m) { return m.Read(0x100 | ++s); }
  /// Goes to an interrupt's routine, as the processor does. It returns with RTI
  template <class M> void Interrupt(M &m, uint16_t to) { Push(m, pc >> 8); Push(m, pc & 255); Push(m, (p & ~kB) | kOne); p |= kI; pc = to; }
  template <class M> void Rts(M &m) { const int l = Pull(m), h = Pull(m); pc = uint16_t((h << 8 | l) + 1); }
  template <class M> void Rti(M &m) { p = (Pull(m) & ~kB) | kOne; const int l = Pull(m), h = Pull(m); pc = uint16_t(h << 8 | l); }

  /// One instruction. Returns its cycles
  template <class M> int Step(M &m) {
    const uint8_t op = m.Read(pc++);
    int c = kCycles[op];
    auto imm = [&] { return pc++; };
    auto word = [&] { const int l = m.Read(pc), h = m.Read(uint16_t(pc + 1)); pc += 2; return uint16_t(h << 8 | l); };
    auto zp = [&] { return uint16_t(m.Read(pc++)); };
    auto zpi = [&](uint8_t i) { return uint16_t(uint8_t(m.Read(pc++) + i)); };
    auto at = [&](uint8_t z) { return uint16_t(m.Read(uint8_t(z + 1)) << 8 | m.Read(z)); };
    // the address with an index: reading over the edge of a page takes a cycle more
    auto plus = [&](uint16_t b, uint8_t i, bool reads) { const uint16_t e = uint16_t(b + i); if (reads && (e ^ b) & 0xFF00) ++c; return e; };
    auto nz = [&](uint8_t v) { p = uint8_t((p & ~(kN | kZ)) | (v & kN) | (v ? 0 : kZ)); return v; };
    auto cmp = [&](uint8_t r, uint8_t v) { nz(uint8_t(r - v)); p = uint8_t((p & ~kC) | (r >= v)); };
    auto adc = [&](uint8_t v) {
      const int k = p & kC;
      if (p & kD) {
        int l = (a & 15) + (v & 15) + k, h = (a >> 4) + (v >> 4); const uint8_t bin = uint8_t(a + v + k); if (l > 9) { l += 6; ++h; }
        p = uint8_t((p & ~(kN | kZ | kV | kC)) | (bin ? 0 : kZ) | (h & 8 ? kN : 0) | (~(a ^ v) & (a ^ (h << 4)) & 0x80 ? kV : 0)); if (h > 9) h += 6; if (h > 15) p |= kC;
        a = uint8_t(h << 4 | (l & 15)); return;
      }
      const int r = a + v + k; p = uint8_t((p & ~(kC | kV)) | (r > 255 ? kC : 0) | (~(a ^ v) & (a ^ r) & 0x80 ? kV : 0)); a = nz(uint8_t(r));
    };
    auto sbc = [&](uint8_t v) {
      if (!(p & kD)) return adc(uint8_t(~v));
      const int k = p & kC ? 0 : 1, r = a - v - k; int l = (a & 15) - (v & 15) - k, h = (a >> 4) - (v >> 4); if (l < 0) { l -= 6; --h; } if (h < 0) h -= 6;
      p = uint8_t((p & ~(kC | kV)) | (r >= 0 ? kC : 0) | ((a ^ v) & (a ^ r) & 0x80 ? kV : 0)); nz(uint8_t(r)); a = uint8_t(h << 4 | (l & 15));
    };
    auto asl = [&](uint8_t v) { p = uint8_t((p & ~kC) | v >> 7); return nz(uint8_t(v << 1)); };
    auto lsr = [&](uint8_t v) { p = uint8_t((p & ~kC) | (v & 1)); return nz(uint8_t(v >> 1)); };
    auto rol = [&](uint8_t v) { const uint8_t k = p & kC; p = uint8_t((p & ~kC) | v >> 7); return nz(uint8_t(v << 1 | k)); };
    auto ror = [&](uint8_t v) { const uint8_t k = p & kC; p = uint8_t((p & ~kC) | (v & 1)); return nz(uint8_t(v >> 1 | k << 7)); };
    auto change = [&](uint16_t e, auto f) { m.Write(e, f(m.Read(e))); };
    auto branch = [&](bool yes) { const int8_t d = int8_t(m.Read(pc++)); if (yes) { const uint16_t t = uint16_t(pc + d); c += (t ^ pc) & 0xFF00 ? 2 : 1; pc = t; } };
    auto bit = [&](uint8_t v) { p = uint8_t((p & ~(kN | kV | kZ)) | (v & (kN | kV)) | (a & v ? 0 : kZ)); };

    // The eight instructions with an accumulator share their ways to an address
    if ((op & 3) == 1) {
      const bool store = (op & 0xE0) == 0x80; uint16_t e = 0;
      switch (op & 0x1C) {
        case 0x00: e = at(uint8_t(m.Read(pc++) + x)); break;
        case 0x04: e = zp(); break;
        case 0x08: e = imm(); break; // $89 would store into the program: not in the book
        case 0x0C: e = word(); break;
        case 0x10: e = plus(at(m.Read(pc++)), y, !store); break;
        case 0x14: e = zpi(x); break;
        case 0x18: e = plus(word(), y, !store); break;
        case 0x1C: e = plus(word(), x, !store); break;
      }
      if (store) { if (op == 0x89) ++unknown; else m.Write(e, a); return c; }
      const uint8_t v = m.Read(e);
      switch (op >> 5) { case 0: a = nz(a | v); break; case 1: a = nz(a & v); break; case 2: a = nz(a ^ v); break; case 3: adc(v); break; case 5: a = nz(v); break; case 6: cmp(a, v); break; case 7: sbc(v); break; }
      return c;
    }
    switch (op) {
      case 0x00: ++pc; Push(m, pc >> 8); Push(m, pc & 255); Push(m, p | kB | kOne); p |= kI; pc = uint16_t(m.Read(0xFFFF) << 8 | m.Read(0xFFFE)); break;
      case 0x06: change(zp(), asl); break; case 0x16: change(zpi(x), asl); break; case 0x0E: change(word(), asl); break; case 0x1E: change(plus(word(), x, false), asl); break; case 0x0A: a = asl(a); break;
      case 0x26: change(zp(), rol); break; case 0x36: change(zpi(x), rol); break; case 0x2E: change(word(), rol); break; case 0x3E: change(plus(word(), x, false), rol); break; case 0x2A: a = rol(a); break;
      case 0x46: change(zp(), lsr); break; case 0x56: change(zpi(x), lsr); break; case 0x4E: change(word(), lsr); break; case 0x5E: change(plus(word(), x, false), lsr); break; case 0x4A: a = lsr(a); break;
      case 0x66: change(zp(), ror); break; case 0x76: change(zpi(x), ror); break; case 0x6E: change(word(), ror); break; case 0x7E: change(plus(word(), x, false), ror); break; case 0x6A: a = ror(a); break;
      case 0xE6: change(zp(), [&](uint8_t v) { return nz(uint8_t(v + 1)); }); break; case 0xF6: change(zpi(x), [&](uint8_t v) { return nz(uint8_t(v + 1)); }); break;
      case 0xEE: change(word(), [&](uint8_t v) { return nz(uint8_t(v + 1)); }); break; case 0xFE: change(plus(word(), x, false), [&](uint8_t v) { return nz(uint8_t(v + 1)); }); break;
      case 0xC6: change(zp(), [&](uint8_t v) { return nz(uint8_t(v - 1)); }); break; case 0xD6: change(zpi(x), [&](uint8_t v) { return nz(uint8_t(v - 1)); }); break;
      case 0xCE: change(word(), [&](uint8_t v) { return nz(uint8_t(v - 1)); }); break; case 0xDE: change(plus(word(), x, false), [&](uint8_t v) { return nz(uint8_t(v - 1)); }); break;
      case 0xA2: x = nz(m.Read(imm())); break; case 0xA6: x = nz(m.Read(zp())); break; case 0xB6: x = nz(m.Read(zpi(y))); break; case 0xAE: x = nz(m.Read(word())); break; case 0xBE: x = nz(m.Read(plus(word(), y, true))); break;
      case 0xA0: y = nz(m.Read(imm())); break; case 0xA4: y = nz(m.Read(zp())); break; case 0xB4: y = nz(m.Read(zpi(x))); break; case 0xAC: y = nz(m.Read(word())); break; case 0xBC: y = nz(m.Read(plus(word(), x, true))); break;
      case 0x86: m.Write(zp(), x); break; case 0x96: m.Write(zpi(y), x); break; case 0x8E: m.Write(word(), x); break;
      case 0x84: m.Write(zp(), y); break; case 0x94: m.Write(zpi(x), y); break; case 0x8C: m.Write(word(), y); break;
      case 0xE0: cmp(x, m.Read(imm())); break; case 0xE4: cmp(x, m.Read(zp())); break; case 0xEC: cmp(x, m.Read(word())); break;
      case 0xC0: cmp(y, m.Read(imm())); break; case 0xC4: cmp(y, m.Read(zp())); break; case 0xCC: cmp(y, m.Read(word())); break;
      case 0x24: bit(m.Read(zp())); break; case 0x2C: bit(m.Read(word())); break;
      case 0x10: branch(!(p & kN)); break; case 0x30: branch(p & kN); break; case 0x50: branch(!(p & kV)); break; case 0x70: branch(p & kV); break;
      case 0x90: branch(!(p & kC)); break; case 0xB0: branch(p & kC); break; case 0xD0: branch(!(p & kZ)); break; case 0xF0: branch(p & kZ); break;
      case 0x20: { const uint16_t to = word(), back = uint16_t(pc - 1); Push(m, back >> 8); Push(m, back & 255); pc = to; break; }
      case 0x4C: pc = word(); break;
      case 0x6C: { const uint16_t e = word(); pc = uint16_t(m.Read(uint16_t((e & 0xFF00) | uint8_t(e + 1))) << 8 | m.Read(e)); break; } // at the end of a page it reads the page's start, as the real one
      case 0x60: Rts(m); break; case 0x40: Rti(m); break;
      case 0x08: Push(m, p | kB | kOne); break; case 0x28: p = (Pull(m) & ~kB) | kOne; break; case 0x48: Push(m, a); break; case 0x68: a = nz(Pull(m)); break;
      case 0x18: p &= ~kC; break; case 0x38: p |= kC; break; case 0x58: p &= ~kI; break; case 0x78: p |= kI; break; case 0xB8: p &= ~kV; break; case 0xD8: p &= ~kD; break; case 0xF8: p |= kD; break;
      case 0xAA: x = nz(a); break; case 0x8A: a = nz(x); break; case 0xA8: y = nz(a); break; case 0x98: a = nz(y); break; case 0xBA: x = nz(s); break; case 0x9A: s = x; break;
      case 0xE8: x = nz(uint8_t(x + 1)); break; case 0xCA: x = nz(uint8_t(x - 1)); break; case 0xC8: y = nz(uint8_t(y + 1)); break; case 0x88: y = nz(uint8_t(y - 1)); break;
      case 0xEA: break;
      default: ++unknown; break;
    }
    return c;
  }

 private:
  static constexpr uint8_t kCycles[256] = {
      7, 6, 2, 8, 3, 3, 5, 5, 3, 2, 2, 2, 4, 4, 6, 6, 2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7, 6, 6, 2, 8, 3, 3, 5, 5, 4, 2, 2, 2, 4, 4, 6, 6, 2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7,
      6, 6, 2, 8, 3, 3, 5, 5, 3, 2, 2, 2, 3, 4, 6, 6, 2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7, 6, 6, 2, 8, 3, 3, 5, 5, 4, 2, 2, 2, 5, 4, 6, 6, 2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7,
      2, 6, 2, 6, 3, 3, 3, 3, 2, 2, 2, 2, 4, 4, 4, 4, 2, 6, 2, 6, 4, 4, 4, 4, 2, 5, 2, 5, 5, 5, 5, 5, 2, 6, 2, 6, 3, 3, 3, 3, 2, 2, 2, 2, 4, 4, 4, 4, 2, 5, 2, 5, 4, 4, 4, 4, 2, 4, 2, 4, 4, 4, 4, 4,
      2, 6, 2, 8, 3, 3, 5, 5, 2, 2, 2, 2, 4, 4, 6, 6, 2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7, 2, 6, 2, 8, 3, 3, 5, 5, 2, 2, 2, 2, 4, 4, 6, 6, 2, 5, 2, 8, 4, 4, 6, 6, 2, 4, 2, 7, 4, 4, 7, 7};
};
}  // namespace mos
