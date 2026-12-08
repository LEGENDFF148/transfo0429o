# transfo0429o -a c++ chess engine

A UCI chess engine written in C++20 with an NNUE evaluation. The trained network is embedded in the executable, so the engine is a single standalone file.

- **Author:** Ranjeet Chaudhary
- **Version:** 1.0
- **Protocol:** UCI (use with Cutechess, Arena, En Croissant, fastchess, etc.)

## Download

Prebuilt Windows executables are on the main page.

## Building

Requirements: Windows, GCC 10 or newer (MinGW-w64: MSYS2 UCRT64 or w64devkit).

```bat
build.bat            :: optimised for the machine you build on (-march=native)
build.bat portable   :: runs on any AVX2/BMI2 CPU (-march=haswell)
buildxneon.bat       :: compiles smi/popcnt
```

The script finds a C++20-capable `g++` automatically (or use `set CXX=C:\path\to\g++.exe`), and enables LTO when the compiler supports it. The output is `transfo0429o.exe`.

The network file `engine/quantised.bin` is embedded into the executable at build time with the assembler's `.incbin` directive. No separate `.bin` file is needed to run the engine. If the embedded net is ever invalid, the engine falls back to looking for `quantised.bin` next to the executable.

To use a different network: `set NET_BIN=engine\yournet.bin` before running `build.bat`.

## Repository layout

```
main.cpp         entry point
engine/          engine sources (board, move generation, search, NNUE, ...)
engine/quantised.bin   quantised network (embedded into the exe)
build.bat        Windows build script
```

## Evaluation (NNUE)

| Property | Value |
|---|---|
| Inputs | 768 (12 piece types x 64 squares), perspective-based (side to move / opponent) |
| King buckets | 10, with horizontal mirroring when the king is on files e-h |
| Hidden layer | 1024 neurons per perspective |
| Activation | SCReLU (clamp to [0, 255], then square) |
| Output buckets | 8, selected by piece count |
| Quantisation | int16 weights, QA = 255, QB = 64, output scale 400 |
| Updates | Incremental accumulator updates, with per-king-bucket refresh caches |
| SIMD | AVX2 |

Network provenance:

- **Trainer:** bullet, 3_input_buckets.rs
- **Training data:** leela chess zero (test80 publilc dataset)
- **Origin statement:The network was trained from scratch by the author. It is not a Stockfish network and is not derived from one.

## Search and other features

- Board representation and move generation (bitboards, -----)
- Search (alpha-beta / PVS, iterative deepening, aspiration windows)
- Transposition table
- Pruning and reductions (null move, LMR, futility, etc.)
- Move ordering (history, killers, SEE)
- Time management
- Multithreading (Lazy SMP)

## UCI options

id name trancfo0429o 1.0
id author Ranjeet
option name EvalFile type string default <embedded>
option name Hash type spin default 64 min 1 max 65536
option name Threads type spin default 1 min 1 max 64
option name MoveOverhead type spin default 30 min 0 max 5000
option name ThreadVoting type check default false
option name Clear Hash type button
option name UseNullMove type check default true
option name UseLMR type check default true
option name UseFutilityPruning type check default true
option name UseLateMovePruning type check default true
option name UseAspiration type check default true
option name LMRScale type spin default 98 min 25 max 300
option name NullMoveReduction type spin default 1 min 1 max 5
option name FutilityMargin type spin default 118 min 0 max 500
option name LateMoveFutilityMargin type spin default 98 min 0 max 500
option name AspirationWindow type spin default 70 min 10 max 500
option name AspirationDepth type spin default 2 min 2 max 10
option name NullMoveMargin type spin default 200 min 0 max 500
option name DeltaBaseMargin type spin default 200 min 0 max 500
option name DeltaPieceMargin type spin default 900 min 0 max 2000
option name UseSingularExt type check default true
option name SEMinDepth type spin default 8 min 1 max 20
option name SEBetaMargin type spin default 30 min 0 max 200
option name SEDoubleMargin type spin default 60 min 0 max 300
option name SEDoubleLimit type spin default 2 min 0 max 5
uciok

## Testing

TODO: tests done(not enough)

## Rating lists

- **CCRL:** TODO (not tested)
- **IJCCRL:** submitted for the Original UCI Track
