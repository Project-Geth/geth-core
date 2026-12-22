# Notices

Project Geth works on Mass Effect: Andromeda, a BioWare / Electronic Arts
title. Two kinds of content live in this repository and they are not treated
the same way.

## 1. MEA-derived facts: no claim

The save-file format, its field layouts, byte offsets, CRC parameters, op
sequences and container arithmetic were **discovered**, not authored. They are
observations about a game that already exists, so there is nothing here to
own. A format specification describes the game; it does not invent it.

This covers, without limitation:

- the container framing identity, the CRC seed and the CRC algorithm
- the `SaveData` field order and the 13-agent key table
- every observed value, offset, length and sentinel recorded in the specs
- the reference-DLL call sequences used as the parse oracle

Anyone may use these freely, including commercially.

## 2. Original work: claimed

Code, harnesses, build scripts and test suites were written from scratch for
this project and are claimed under the MIT License in `LICENSE`:

- `src/saveformat/geth_save.h` and `src/saveformat/rt_main.cpp`
- `UE/Project_Geth/Source/Project_Geth/**`, namely the save codec, the UE
  integration glue and the automation tests
- `src/saveformat/build.bat`, `UE/build_ue.bat`, `UE/run_save_tests.bat`

Files that remain Unreal Engine template scaffolding keep Epic Games'
copyright notice and are not re-licensed by this project.

## 3. Methodology and strategy

The reconstruction methodology, the gate structure and the staged approach are
original and are treated as part of the claimed work.

## 4. Third-party marks

Mass Effect, Andromeda, Frostbite and related marks belong to their respective
owners. This is fan work and is not endorsed by or affiliated with Electronic
Arts unless stated otherwise.