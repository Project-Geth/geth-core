// Copyright (c) 2026 Ætherknot. SPDX-License-Identifier: MIT
// Project Geth - MEA save format, C++ reference implementation.
// Mirrors the IL-verified op sequence in docs/APPENDIX_SAVEDATA_SCHEMA.md v0.2.
// Byte-exact round-trip target: the reference DLL fixed point (gen1).
// Standalone (cl.exe) and UE-5.9 module friendly: no external deps, C++17.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <stdexcept>

namespace geth {

// ---------- bit IO, LSB-first, word-at-a-time (mirrors probe2.BR) ----------
class BitReader {
public:
    explicit BitReader(const std::vector<uint8_t>& b) : b_(b) {}
    uint64_t bits(int n) {
        if (n <= 0) return 0;
        size_t b0 = p_ >> 3; int bo = p_ & 7;
        int nb = (bo + n + 7) / 8;
        uint64_t chunk = 0;
        int lim = nb < 8 ? nb : 8;              // at most 8 bytes fit in a uint64 (shift 64 is UB)
        for (int i = 0; i < lim && b0 + i < (int)b_.size(); ++i)
            chunk |= (uint64_t)b_[b0 + i] << (8 * i);
        uint64_t v = (chunk >> bo) & ((n >= 64) ? ~0ull : ((1ull << n) - 1));
        if (nb > 8 && bo + n > 64) {            // bits from the 9th byte, low bo bits of it
            uint64_t hi = (b0 + 8 < b_.size()) ? (uint64_t)b_[b0 + 8] : 0;
            int take = bo + n - 64;             // 1..7
            v |= (hi & ((1ull << take) - 1)) << (64 - bo);
        }
        p_ += n;
        return v;
    }
    uint64_t pos() const { return p_; }
    void set_pos(uint64_t p) { p_ = p; }
    uint64_t u8()  { return bits(8); }
    uint64_t u16() { return bits(16); }
    uint64_t u32() { return bits(32); }
    uint64_t u64() { return bits(64); }
    bool boolean() { return bits(1) != 0; }
    std::pair<uint64_t, uint64_t> pushlen(int nb) {
        uint64_t L = bits(nb); uint64_t s = p_; return {L, s};
    }
    void poplen(uint64_t L, uint64_t s) {
        if (p_ != s + L)
            throw std::runtime_error("frame underrun/overrun at bit " + std::to_string(p_) +
                                     " want " + std::to_string(s + L) +
                                     " (s=" + std::to_string(s) + " L=" + std::to_string(L) + ")");
    }
    std::string string() {
        uint64_t n = u16();
        std::string s; s.reserve((size_t)n);
        for (uint64_t i = 0; i < n; ++i) s += (char)bits(8);
        return s;
    }
    // read ceil(n/8) bytes from the current position (raw capture helper)
    std::vector<uint8_t> raw_bytes(uint64_t n) {
        size_t cnt = (size_t)((n + 7) / 8);
        std::vector<uint8_t> out(cnt);
        for (size_t i = 0; i < cnt; ++i) out[i] = (uint8_t)bits(8);
        return out;
    }
private:
    const std::vector<uint8_t>& b_;
    uint64_t p_ = 0;
};

class BitWriter {
public:
    void write_bits(uint64_t v, int n) {
        if (n <= 0) return;
        uint64_t m = (n >= 64) ? ~0ull : ((1ull << n) - 1);
        v &= m;
        if (nb_ > 0 && n + nb_ > 64) {          // fill the current byte, then write the rest
            int k = 64 - nb_;
            write_bits(v & ((1ull << k) - 1), k);
            write_bits(v >> k, n - k);
            return;
        }
        cur_ |= v << nb_;
        nb_ += n;
        while (nb_ >= 8) { out_.push_back((uint8_t)cur_); cur_ >>= 8; nb_ -= 8; }
    }
    void u8(uint64_t v)  { write_bits(v, 8); }
    void u16(uint64_t v) { write_bits(v, 16); }
    void u32(uint64_t v) { write_bits(v, 32); }
    void u64(uint64_t v) { write_bits(v, 64); }
    void boolean(bool v) { write_bits(v ? 1 : 0, 1); }
    void string(const std::string& s) { u16(s.size()); for (char c : s) u8((uint8_t)(unsigned char)c); }
    void pushlen(int nb, uint64_t L) { write_bits(L, nb); }
    // write exactly n bits of a captured raw byte vector
    void raw_bits_n(const std::vector<uint8_t>& v, uint64_t n) {
        size_t full = (size_t)(n / 8); uint32_t rem = (uint32_t)(n % 8);
        for (size_t i = 0; i < full; ++i) write_bits(v[i], 8);
        if (rem) write_bits(v[full] & ((1u << rem) - 1u), (int)rem);
    }
    // absolute seek: truncate past the target, position cursor mid-byte if needed
    void set_pos(uint64_t p) {
        size_t byte = (size_t)(p >> 3);
        if (out_.size() > byte) out_.resize(byte);
        cur_ = 0; nb_ = (int)(p & 7);
    }
    // in-place bit patch at an absolute position (does not move the cursor, does not truncate)
    void patch(uint64_t p, uint64_t v, uint64_t n) {
        for (uint64_t k = 0; k < n; ++k) {
            size_t byte = (size_t)((p + k) >> 3);
            if (out_.size() <= byte) out_.resize(byte + 1, 0);
            uint64_t bit = (v >> k) & 1;
            uint8_t cur = out_[byte];
            if (bit) cur |= (uint8_t)(1u << ((p + k) & 7));
            else     cur &= (uint8_t)~(1u << ((p + k) & 7));
            out_[byte] = cur;
        }
    }
    void flush() { if (nb_ > 0) { out_.push_back((uint8_t)(cur_ & 0xff)); cur_ = 0; nb_ = 0; } }
    const std::vector<uint8_t>& data() const { return out_; }
    uint64_t pos() const { return (uint64_t)out_.size() * 8 + nb_; }
private:
    std::vector<uint8_t> out_;
    uint64_t cur_ = 0;
    int nb_ = 0;
};

// ---------- CRC32 (reflected, poly 0xEDB88320) == zlib.crc32(payload, seed) ----------
inline uint32_t crc32(const uint8_t* d, size_t n, uint32_t seed) {
    static uint32_t tab[256]; static bool init = false;
    if (!init) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(c & 1)));
            tab[i] = c;
        }
        init = true;
    }
    uint32_t c = seed ^ 0xffffffffu;
    for (size_t i = 0; i < n; ++i) c = (c >> 8) ^ tab[(c ^ d[i]) & 0xff];
    return c ^ 0xffffffffu;
}

// pack a captured raw byte vector's first `n` bits into a uint64 (n <= 64 here)
inline uint64_t bits_of(const std::vector<uint8_t>& v) {
    uint64_t x = 0;
    size_t nb = v.size() < 8 ? v.size() : 8;
    for (size_t i = 0; i < nb; ++i) x |= (uint64_t)v[i] << (8 * i);
    return x;
}

// ---------- model ----------
struct HeapEntry {
    std::string name; uint64_t lens = 0;
    uint64_t a = 0, b = 0, type = 0, d = 0, f = 0, g = 0, h = 0; bool e = false; uint64_t skipbit = 0;
};
struct AgentIndexEntry { uint64_t key = 0; uint64_t offs[5] = {0,0,0,0,0}; };
struct MapEntry { uint64_t key = 0; bool b0 = false, b1 = false; uint64_t p0 = 0, p1 = 0; };
struct EntityBlob { uint64_t len = 0; std::vector<uint8_t> bits; };
struct EntityRec { uint64_t key = 0; EntityBlob d0, d1; };
struct CcaEntry { uint64_t len = 0, type = 0, key = 0; std::vector<uint8_t> raw; };

struct SaveModel {
    uint64_t magic = 0x0A45564153004246ull;
    bool flag = false; uint64_t flag_extra = 0;
    uint64_t ts = 0; std::string fn;
    uint64_t vers[4] = {0,0,0,0}; uint64_t v0 = 0; uint64_t build = 0;
    std::string level; uint64_t unk1 = 0;
    std::vector<std::string> bundles;
    std::vector<std::pair<std::string,std::string>> layerdict;
    std::vector<uint64_t> ld_lens;
    uint64_t nheaps = 0; std::vector<HeapEntry> heaps;
    uint64_t unk2n = 0; std::vector<std::vector<uint64_t>> unk2; std::vector<uint64_t> unk2_lens;
    uint64_t levelhash[4] = {0,0,0,0};
    uint64_t z20 = 0; uint64_t unk3 = 0, unk4 = 0; bool unk5 = false;
    uint64_t fpL = 0, v6 = 0, v7 = 0; std::vector<uint8_t> v7raw;
    std::vector<uint8_t> blockRaw; uint64_t blockBits = 0;
    uint64_t L1 = 0, L2 = 0; std::string na, nb, nc;
    uint64_t x8 = 0; uint64_t gx[4] = {0,0,0,0}; uint64_t x10 = 0;
    uint64_t z26 = 0;
    uint64_t regionLen = 0; std::vector<uint8_t> regionRaw;
    std::vector<AgentIndexEntry> agents;
    uint64_t Lm = 0; std::vector<MapEntry> map;
    std::vector<uint64_t> unk11; uint64_t n17 = 0; std::vector<std::vector<uint64_t>> n17e;
    std::vector<uint64_t> n17_lens; std::vector<uint64_t> n17_u32;
    std::vector<uint64_t> unk12;
    uint64_t La = 0; uint64_t na2 = 0;
    std::vector<std::pair<uint64_t,uint64_t>> atypes;
    uint64_t inlineBits = 0; std::vector<uint8_t> agentInlineRaw;
    uint64_t Lc = 0; uint64_t unk13 = 0; uint64_t n45 = 0; std::vector<CcaEntry> cca;
    std::vector<EntityRec> ents;
};

// ---------- parse (ops 1-91, mirrors probe2 exactly) ----------
inline SaveModel parse_body(const std::vector<uint8_t>& body) {
    BitReader r(body); SaveModel m;
#define CK(x) do { if (getenv("GETH_DEBUG")) std::fprintf(stderr, "CK %-14s bit %llu\n", x, (unsigned long long)r.pos()); } while (0)
    m.magic = r.u64();
    if (m.magic != 0x0A45564153004246ull) throw std::runtime_error("bad magic");
    m.flag = r.boolean(); if (m.flag) m.flag_extra = r.u32();
    m.ts = r.u64(); m.fn = r.string();
    for (int i = 0; i < 4; ++i) m.vers[i] = r.u16();
    m.v0 = m.vers[1]; m.build = r.u32(); m.level = r.string();
    m.unk1 = r.u32();
    uint64_t    n = r.u16();
    for (uint64_t i = 0; i < n; ++i) m.bundles.push_back(r.string());
    CK("bundles");
    n = r.u16();
    for (uint64_t i = 0; i < n; ++i) {
        auto f = r.pushlen(24);
        std::string a = r.string(), b = r.string();
        r.poplen(f.first, f.second);
        m.layerdict.push_back({a, b});
        m.ld_lens.push_back(f.first);
    }
    CK("layerdict");
    m.nheaps = r.bits(12);
    for (uint64_t i = 0; i < m.nheaps; ++i) {
        auto f = r.pushlen(24); HeapEntry h; h.lens = f.first;
        h.name = r.string(); h.a = r.u32(); h.b = r.u32(); h.type = r.u8(); h.d = r.u32();
        h.e = r.boolean(); h.f = r.u8(); h.g = r.u8(); h.h = r.u32();
        if (m.v0 < 17) { h.skipbit = r.bits(1); }
        r.poplen(f.first, f.second);
        m.heaps.push_back(h);
    }
    CK("heaps");
    m.unk2n = r.bits(12);
    for (uint64_t i = 0; i < m.unk2n; ++i) {
        auto f = r.pushlen(24);
        std::vector<uint64_t> e; e.push_back(r.u16()); e.push_back(r.u16()); e.push_back(r.u8());
        r.poplen(f.first, f.second);
        m.unk2.push_back(e); m.unk2_lens.push_back(f.first);
    }
    CK("unk2");
    for (int i = 0; i < 4; ++i) m.levelhash[i] = r.u32();
    CK("levelhash");
    m.z20 = r.bits(20);
    m.unk3 = r.u16();
    if (!(m.unk3 < 5)) m.unk4 = r.u16();
    m.unk5 = r.boolean();
    CK("unk5");
    auto fp = r.pushlen(26); m.fpL = fp.first;
    m.v6 = r.bits(26);
    { uint64_t bstart = r.pos(); m.v7 = r.u32();
      uint64_t before = r.pos();
      r.bits(m.v7);                       // the "skip" is the entity blob (v7 == 24 + d1.len)
      r.set_pos(bstart); m.blockRaw = r.raw_bytes(32 + m.v7); m.blockBits = 32 + m.v7;
      r.set_pos(before + m.v7); }
    CK("v8");
    if (getenv("GETH_DEBUG")) std::fprintf(stderr, "   fpL=%llu v6=%llu v7=%llu\n",
        (unsigned long long)m.fpL, (unsigned long long)m.v6, (unsigned long long)m.v7);
    int pushnb = (m.v0 < 18) ? 6 : 24;
    auto f1 = r.pushlen(pushnb);
    auto f2 = r.pushlen(24);
    m.L1 = f1.first; m.L2 = f2.first;
    m.na = r.string(); m.nb = r.string(); m.nc = r.string();
    r.poplen(m.L2, f2.second);
    m.x8 = r.u32();
    for (int i = 0; i < 4; ++i) m.gx[i] = r.u32();
    m.x10 = r.u32();
    r.poplen(m.L1, f1.second);
    m.z26 = r.bits(26);
    m.regionLen = r.u32();
    { uint64_t before = r.pos(); m.regionRaw = r.raw_bytes(m.regionLen); r.set_pos(before + m.regionLen); }
    CK("region");
    uint64_t na = r.bits(4);
    for (uint64_t i = 0; i < na; ++i) {
        AgentIndexEntry e; e.key = r.u8();
        for (int k = 0; k < 5; ++k) e.offs[k] = r.bits(26);
        m.agents.push_back(e);
    }
    CK("agentidx");
    auto fm = r.pushlen(24); m.Lm = fm.first;
    uint64_t nmap = r.u16();
    for (uint64_t i = 0; i < nmap; ++i) {
        MapEntry e; e.key = r.u32();
        e.b0 = r.boolean(); if (e.b0) e.p0 = r.bits(26);
        e.b1 = r.boolean(); if (e.b1) e.p1 = r.bits(26);
        m.map.push_back(e);
    }
    uint64_t n11 = r.u16();
    for (uint64_t i = 0; i < n11; ++i) m.unk11.push_back(r.u32());
    m.n17 = r.u16();
    for (uint64_t i = 0; i < m.n17; ++i) {
        auto f = r.pushlen(24); m.n17_lens.push_back(f.first);
        m.n17_u32.push_back(r.u32());
        uint64_t c = r.u16();
        std::vector<uint64_t> e;
        for (uint64_t k = 0; k < c; ++k) e.push_back(r.u32());
        r.poplen(f.first, f.second);
        m.n17e.push_back(e);
    }
    uint64_t n12 = r.u16();
    for (uint64_t i = 0; i < n12; ++i) m.unk12.push_back(r.u32());
    r.poplen(m.Lm, fm.second);
    auto fa = r.pushlen(24); m.La = fa.first;
    m.na2 = r.bits(4);
    for (uint64_t i = 0; i < m.na2; ++i) {
        uint64_t t = r.u32(); uint64_t k = r.u8();
        m.atypes.push_back({t, k});
    }
    m.inlineBits = (fa.second + m.La) - r.pos();
    m.agentInlineRaw = r.raw_bytes(m.inlineBits);
    r.set_pos(fa.second + m.La);
    r.poplen(m.La, fa.second);
    if (r.pos() != m.v6) throw std::runtime_error("position != V_6 after agent frame");
    auto fc = r.pushlen(32); m.Lc = fc.first;
    m.unk13 = r.u16();
    if (m.unk13 == 1) {
        m.n45 = r.u16();
        for (uint64_t i = 0; i < m.n45; ++i) {
            auto f = r.pushlen(24); CcaEntry c;
            c.len = f.first; c.type = r.u32(); c.key = r.u16();
            { uint64_t rem = (f.second + c.len) - r.pos();
              c.raw = r.raw_bytes(rem);
              r.set_pos(f.second + c.len); }
            r.poplen(c.len, f.second);
            m.cca.push_back(c);
        }
    }
    r.poplen(m.Lc, fc.second);
    CK("ccaend");
    for (auto& e : m.map) {
        EntityRec er; er.key = e.key;
        if (e.b0) { r.set_pos(e.p0); uint64_t L = r.bits(24); er.d0.len = L; er.d0.bits = r.raw_bytes(L); }
        if (e.b1) { r.set_pos(e.p1); uint64_t L = r.bits(24); er.d1.len = L; er.d1.bits = r.raw_bytes(L); }
        m.ents.push_back(er);
    }
    if (getenv("GETH_DEBUG")) {
        std::fprintf(stderr, "   body bits=%llu nmap=%llu nents=%llu\n",
            (unsigned long long)(body.size() * 8), (unsigned long long)m.map.size(), (unsigned long long)m.ents.size());
        for (size_t i = 0; i < m.map.size(); ++i) {
            const EntityRec& er = m.ents[i];
            std::fprintf(stderr, "   ent[%zu] key=%llu b0=%d p0=%llu b1=%d p1=%llu d0.len=%llu d1.len=%llu d1end=%llu\n",
                i, (unsigned long long)m.map[i].key, (int)m.map[i].b0, (unsigned long long)m.map[i].p0,
                (int)m.map[i].b1, (unsigned long long)m.map[i].p1,
                (unsigned long long)er.d0.len, (unsigned long long)er.d1.len,
                (unsigned long long)(m.map[i].p1 + 24 + er.d1.len));
        }
    }
    return m;
}

// ---------- write (inverse; raw segments replayed verbatim, exact lengths) ----------
inline std::vector<uint8_t> write_body(const SaveModel& m) {
    BitWriter w;
    w.u64(m.magic);
    w.boolean(m.flag); if (m.flag) w.u32(m.flag_extra);
    if (getenv("GETH_DEBUG")) std::fprintf(stderr, "emit ts=%llu\n", (unsigned long long)m.ts);
    w.u64(m.ts); w.string(m.fn);
    for (int i = 0; i < 4; ++i) w.u16(m.vers[i]);
    w.u32(m.build); w.string(m.level);
    w.u32(m.unk1);
    w.u16(m.bundles.size());
    for (auto& s : m.bundles) w.string(s);
    w.u16(m.layerdict.size());
    for (size_t i = 0; i < m.layerdict.size(); ++i) {
        w.pushlen(24, m.ld_lens[i]);
        w.string(m.layerdict[i].first); w.string(m.layerdict[i].second);
    }
    w.write_bits(m.nheaps, 12);
    for (auto& h : m.heaps) {
        w.pushlen(24, h.lens);
        w.string(h.name); w.u32(h.a); w.u32(h.b); w.u8(h.type); w.u32(h.d);
        w.boolean(h.e); w.u8(h.f); w.u8(h.g); w.u32(h.h);
        if (m.v0 < 17) w.write_bits(h.skipbit, 1);
    }
    w.write_bits(m.unk2n, 12);
    for (size_t i = 0; i < m.unk2.size(); ++i) {
        w.pushlen(24, m.unk2_lens[i]);
        w.u16(m.unk2[i][0]); w.u16(m.unk2[i][1]); w.u8(m.unk2[i][2]);
    }
    for (int i = 0; i < 4; ++i) w.u32(m.levelhash[i]);
    w.write_bits(m.z20, 20);
    w.u16(m.unk3);
    if (!(m.unk3 < 5)) w.u16(m.unk4);
    w.boolean(m.unk5);
    w.pushlen(26, m.fpL);
    w.write_bits(m.v6, 26);
    w.raw_bits_n(m.blockRaw, m.blockBits);
    w.pushlen((m.v0 < 18) ? 6 : 24, m.L1);
    w.pushlen(24, m.L2);
    w.string(m.na); w.string(m.nb); w.string(m.nc);
    w.u32(m.x8);
    for (int i = 0; i < 4; ++i) w.u32(m.gx[i]);
    w.u32(m.x10);
    w.write_bits(m.z26, 26);
    w.u32(m.regionLen);
    w.raw_bits_n(m.regionRaw, m.regionLen);
    w.write_bits(m.agents.size(), 4);
    for (auto& a : m.agents) {
        w.u8(a.key);
        for (int k = 0; k < 5; ++k) w.write_bits(a.offs[k], 26);
    }
    w.pushlen(24, m.Lm);
    w.u16(m.map.size());
    for (auto& e : m.map) {
        w.u32(e.key);
        w.boolean(e.b0); if (e.b0) w.write_bits(e.p0, 26);
        w.boolean(e.b1); if (e.b1) w.write_bits(e.p1, 26);
    }
    w.u16(m.unk11.size()); for (auto v : m.unk11) w.u32(v);
    w.u16(m.n17);
    for (size_t i = 0; i < m.n17e.size(); ++i) {
        w.pushlen(24, m.n17_lens[i]); w.u32(m.n17_u32[i]);
        w.u16(m.n17e[i].size());
        for (auto v : m.n17e[i]) w.u32(v);
    }
    w.u16(m.unk12.size()); for (auto v : m.unk12) w.u32(v);
    w.pushlen(24, m.La);
    w.write_bits(m.na2, 4);
    for (auto& t : m.atypes) { w.u32(t.first); w.u8(t.second); }
    w.raw_bits_n(m.agentInlineRaw, m.inlineBits);
    w.pushlen(32, m.Lc);
    w.u16(m.unk13);
    if (m.unk13 == 1) {
        w.u16(m.cca.size());
        for (auto& c : m.cca) { w.pushlen(24, c.len); w.u32(c.type); w.u16(c.key); w.raw_bits_n(c.raw, (c.len) - 32 - 16); }
    }
    for (auto& er : m.ents) { (void)er; }
    // entity blobs: in-place absolute patches (positions stored in the map)
    for (size_t i = 0; i < m.map.size(); ++i) {
        const EntityRec& er = m.ents[i];
        if (er.d0.len) { w.patch(m.map[i].p0, er.d0.len, 24); w.patch(m.map[i].p0 + 24, bits_of(er.d0.bits), er.d0.len); }
        if (er.d1.len) { w.patch(m.map[i].p1, er.d1.len, 24); w.patch(m.map[i].p1 + 24, bits_of(er.d1.bits), er.d1.len); }
    }
    w.flush();
    return w.data();
}

} // namespace geth