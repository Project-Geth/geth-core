// Copyright (c) 2026 Ætherknot. SPDX-License-Identifier: MIT
// Stage B round-trip harness: parse a real MEA save with geth_save.h,
// re-emit it, and require byte equality against the input body plus
// container-level checks (magic, lengths, CRCs).
#include "geth_save.h"
#include <cstdio>
#include <fstream>
#include <chrono>
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#pragma comment(lib, "psapi.lib")

static std::vector<uint8_t> read_file(const std::string& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) throw std::runtime_error("open failed: " + p);
    std::vector<uint8_t> v((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    return v;
}

int main(int argc, char** argv) {
    if (argc < 2) { std::printf("usage: rt <savefile>...\n"); return 2; }
    int fail = 0;
    double tot_parse_us = 0, tot_emit_us = 0, tot_body_mb = 0;
    int ok_files = 0;
    for (int i = 1; i < argc; ++i) {
        const std::string path = argv[i];
        try {
            std::vector<uint8_t> d = read_file(path);
            uint64_t magic = 0;
            for (int k = 0; k < 8; ++k) magic |= (uint64_t)d[k] << (8 * k);
            if (magic != 0x534B4E5548434246ull) throw std::runtime_error("not FBCHUNKS");
            uint64_t ver = (uint64_t)d[8] | ((uint64_t)d[9] << 8);
            uint64_t ml = (uint64_t)d[10] | ((uint64_t)d[11] << 8) | ((uint64_t)d[12] << 16) | ((uint64_t)d[13] << 24);
            uint64_t dl = (uint64_t)d[14] | ((uint64_t)d[15] << 8) | ((uint64_t)d[16] << 16) | ((uint64_t)d[17] << 24);
            if (18 + ml + dl != d.size()) throw std::runtime_error("length arithmetic");
            uint32_t mcrc = (uint32_t)d[18] | ((uint32_t)d[19] << 8) | ((uint32_t)d[20] << 16) | ((uint32_t)d[21] << 24);
            uint32_t mcalc = geth::crc32(d.data() + 22, ml - 4, 0x12345678u);
            uint64_t doff = 18 + ml;
            uint32_t dcrc = (uint32_t)d[doff] | ((uint32_t)d[doff+1] << 8) | ((uint32_t)d[doff+2] << 16) | ((uint32_t)d[doff+3] << 24);
            // dataLen INCLUDES its own 4-byte CRC prefix, so the payload is dl-4 bytes.
            // (Verified: crc32(payload, 0x12345678) == stored dcrc, and 18+ml+dl == filesize.)
            std::vector<uint8_t> body(d.begin() + doff + 4, d.begin() + doff + dl);
            uint32_t dcalc = geth::crc32(body.data(), body.size(), 0x12345678u);
            auto t0 = std::chrono::high_resolution_clock::now();
            geth::SaveModel m = geth::parse_body(body);
            auto t1 = std::chrono::high_resolution_clock::now();
            std::vector<uint8_t> out = geth::write_body(m);
            auto t2 = std::chrono::high_resolution_clock::now();
            double parse_us = std::chrono::duration<double, std::micro>(t1 - t0).count();
            double emit_us = std::chrono::duration<double, std::micro>(t2 - t1).count();
            tot_parse_us += parse_us; tot_emit_us += emit_us;
            tot_body_mb += body.size() / 1048576.0; ++ok_files;
            // greedy edit-script profile: at each mismatch, skip the side that
            // re-aligns better over the next 16 bytes
            size_t i = 0, j = 0;
            long lost_from_body = 0, lost_from_out = 0;
            std::vector<std::pair<long,long>> events; // (pos, +1 body byte dropped, -1 out byte dropped)
            const size_t LOOK = 16;
            while (i < body.size() && j < out.size()) {
                if (body[i] == out[j]) { ++i; ++j; continue; }
                int sb = 0, so = 0;
                for (size_t k = 1; k <= LOOK && i + k < body.size(); ++k)
                    if (body[i + k] == out[j]) ++sb;
                for (size_t k = 1; k <= LOOK && j + k < out.size(); ++k)
                    if (body[i] == out[j + k]) ++so;
                if (sb >= so) { ++i; ++lost_from_body; events.emplace_back((long)i, 1); }
                else           { ++j; ++lost_from_out; events.emplace_back((long)j, -1); }
            }
            long tail_b = (long)(body.size() - i), tail_o = (long)(out.size() - j);
            if (!events.empty() || tail_b || tail_o) {
                std::printf("  edit script: %zu events\n", events.size());
                size_t shown = 0;
                for (auto& e : events) {
                    if (shown++ >= 12) { std::printf("  ... %zu more\n", events.size() - shown + 1); break; }
                    long p = e.first;
                    size_t a = p > 8 ? (size_t)p - 8 : 0;
                    size_t b = std::min(body.size(), (size_t)p + 16);
                    std::printf("  @%ld %s body: ", p, e.second > 0 ? "drop-body" : "drop-out ");
                    for (size_t k = a; k < b; ++k) std::printf("%02x", body[k]);
                    std::printf("\n");
                }
                if (tail_b || tail_o) std::printf("  tails: body +%ld out +%ld\n", tail_b, tail_o);
            }
            size_t diffs = events.size() + (tail_b > 0 ? (size_t)tail_b : 0) + (tail_o > 0 ? (size_t)tail_o : 0);
            long first = events.empty() ? -1 : events.front().first;
            long last = first;
            if (out.size() != body.size()) {
                std::printf("%s: LENGTH MISMATCH in=%zu out=%zu\n", path.c_str(), body.size(), out.size());
                auto hex = [](const std::vector<uint8_t>& v, size_t from, size_t to) {
                    for (size_t k = from; k < to; ++k) std::printf("%02x", v[k]);
                    std::printf("\n");
                };
                std::printf("  body tail: "); hex(body, body.size() - 16, body.size());
                std::printf("  out  tail: "); hex(out, out.size() - 16, out.size());
                diffs = 1; first = 0; last = (long)std::min(out.size(), body.size());
            } else {
                for (size_t k = 0; k < body.size(); ++k)
                    if (out[k] != body[k]) { ++diffs; if (first < 0) first = (long)k; last = (long)k; }
            }
            std::printf("%s: ver=%llu metaCRC %s dataCRC %s agents=%zu heaps=%zu bundles=%zu roundtrip diffs=%zu first=%ld last=%ld parse=%.0fus emit=%.0fus\n",
                path.c_str(), (unsigned long long)ver,
                mcrc == mcalc ? "OK" : "BAD", dcrc == dcalc ? "OK" : "BAD",
                m.agents.size(), m.heaps.size(), m.bundles.size(), diffs, first, last,
                parse_us, emit_us);
            if (diffs) fail = 1;
        } catch (std::exception& e) {
            std::printf("%s: ERROR %s\n", path.c_str(), e.what());
            fail = 1;
        }
    }
    if (ok_files) {
        std::printf("AGG files=%d body_total=%.2fMB parse_total=%.0fus emit_total=%.0fus parse_mean=%.0fus emit_mean=%.0fus parse_rate=%.1fMB/s emit_rate=%.1fMB/s\n",
            ok_files, tot_body_mb, tot_parse_us, tot_emit_us,
            tot_parse_us / ok_files, tot_emit_us / ok_files,
            tot_body_mb / (tot_parse_us / 1e6), tot_body_mb / (tot_emit_us / 1e6));
    }
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc)))
        std::printf("PEAK_WORKING_SET_MB=%.1f\n", pmc.PeakWorkingSetSize / 1048576.0);
    return fail;
}