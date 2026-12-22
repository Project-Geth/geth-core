# saveformat

C++17 reference implementation of the MEA `FBCHUNKS` save container and its
bit-packed `SaveData` body. Header-only, no external dependencies, so the same
translation unit drops into a standalone `cl.exe` build or an Unreal Engine 5.9
module unchanged.

## Files

| file | role |
| --- | --- |
| `geth_save.h` | the codec: `BitReader`, `BitWriter`, CRC-32, `SaveModel`, `parse_body`, `write_body` |
| `rt_main.cpp` | round-trip harness: parse a real save, re-emit it, require byte equality |
| `build.bat` | MSVC build + run wrapper (locates VS via `vswhere`) |

## Build and verify

```
build.bat "C:\Users\<you>\Documents\Bioware\Mass Effect Andromeda\Save\Career...-Mission"
```

Expected output for a passing file:

```
BUILD_EXIT=0
<path>: ver=1 metaCRC OK dataCRC OK agents=13 heaps=N bundles=M roundtrip diffs=0 first=-1 last=-1 parse=8760us emit=9933us
AGG files=27 body_total=34.28MB parse_total=236533us emit_total=268193us parse_mean=8760us emit_mean=9933us parse_rate=144.9MB/s emit_rate=127.8MB/s
PEAK_WORKING_SET_MB=12.9
RT_EXIT=0
```

`diffs=0` means the re-emitted body is byte-identical to the parsed body. That is
the S1 acceptance criterion, and it holds for all 27 `FBCHUNKS` career saves in a
standard save directory. The four `ProfOpts*` files are a different container and
are rejected on magic, by design.

## UE automation tests

The same codec is vendored into the UE 5.9 module (`UE/Project_Geth`) and
covered by two automation tests:

- `ProjectGeth.SaveFormat.ContainerFraming`: CRC and container framing on a
  single known-good save, plus a byte-exact round-trip of it.
- `ProjectGeth.SaveFormat.DirectorySweep`: round-trips every save in the
  save directory. With no saves present it reports itself skipped rather
  than failed, so a clean checkout still runs green.

Run headless with `UE/run_save_tests.bat` (override the engine path with
`GETH_UE_ROOT`; the log lands in
`UE/Project_Geth/Saved/GethSaveTests.log`). The S1-era marker-field edit
check is not part of the UE suite; edit-path coverage lives in the
standalone harness.

## Container layout

```
off 0x00  u64   magic 0x534B4E5548434246 ("FBCHUNKS", little endian)
off 0x08  u16   version (1)
off 0x0A  u32   metaLen   <- includes the 4-byte meta CRC prefix
off 0x0E  u32   dataLen   <- includes the 4-byte data CRC prefix
off 0x12  u32   metaCrc
off 0x16  ...   meta payload (metaLen - 4 bytes)
         u32   dataCrc
         ...   data payload (dataLen - 4 bytes)  <- the SaveData bitstream
```

Invariant: `18 + metaLen + dataLen == filesize`.

Both CRCs are reflected CRC-32, poly `0xEDB88320`, seeded `0x12345678`, i.e.
`zlib.crc32(payload, 0x12345678)`. The CRC covers the payload only, not the
prefix.

**The `dataLen`-includes-its-CRC detail is load-bearing.** Reading the payload as
`[doff+4, doff+4+dataLen)` runs four bytes past end of file and yields a body
that is four bytes longer than the real one; the trailing four bytes are then
whatever the allocator left behind, which on a fresh heap is `00 00 00 00`. That
looks exactly like a missing trailing field and is not one.

## Body encoding

The payload is a bit stream, LSB-first, read through `BitReader`. It is not
compressed. `parse_body` mirrors the operation sequence recovered from
`MEA.SaveFormats.SaveData::Read` in `saveformats.il`; `write_body` is its exact
inverse. Opaque regions (bundle payloads, the agent inline frame, the v7 block,
entity sub-blobs) are captured verbatim as bits and replayed, so they round-trip
without being decoded.

Two invariants that cost the most to find:

- `PushFrameLength(n)` reads an `n`-**bit** length. `PopFrameLength` is an exact
  end assertion, so any width asymmetry between the parse and the emit shows up
  as a length mismatch, not as corrupted data.
- `raw_bytes(n)` returns `ceil(n/8)` bytes. Any frame whose length is not a
  multiple of eight needs an explicit `set_pos` back to the frame end, or the
  cursor drifts by up to seven bits.

## Debugging

Set `GETH_DEBUG=1` to get checkpoint traces on stderr: bit positions at each
validated field boundary (`CK bundles`, `CK heaps`, ... `CK ccaend`), the emitted
timestamp, and the entity extent dump. The first divergence in a round-trip is
almost always a parse/emit width asymmetry rather than bad data; diff the two
paths line by line before theorising.