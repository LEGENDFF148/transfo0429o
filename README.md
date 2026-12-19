transfo0429o – A C++ Chess Engine

transfo0429o is a UCI-compatible chess engine written in C++20, featuring NNUE (Efficiently Updatable Neural Network) evaluation, alpha-beta search, and multithreaded Lazy SMP.

The trained neural network is embedded directly into the executable, making the engine a standalone executable without requiring a separate network file.

Author: Ranjeet Chaudhary
Version: 1.1
Language: C++20
Protocol: UCI
Evaluation: NNUE
Default Threads: 4
Default Hash: 64 MB
Reported Elo: 2691 (author-reported)

Compatible UCI chess GUIs include Cutechess, Arena, En Croissant, and fastchess.

Features
UCI protocol support
NNUE neural network evaluation
Embedded neural network
Bitboard-based board representation
Legal move generation
Alpha-beta search
Principal Variation Search (PVS)
Iterative deepening
Aspiration windows
Transposition table
Multithreaded Lazy SMP
Move ordering using history, killers, and SEE
Null-move pruning
Late Move Reductions (LMR)
Futility pruning
Late move pruning
Singular extensions
Configurable search parameters
Incremental NNUE accumulator updates
AVX2 SIMD optimizations
Download

Prebuilt Windows executables are available on the GitHub repository's main page.

The engine executable contains the embedded NNUE network and does not normally require an external network file.

Usage
Download the Windows executable.
Open your preferred chess GUI.
Add the executable as a UCI engine.
Configure the available engine options.
Start analysing positions or playing games.

The engine communicates through the Universal Chess Interface (UCI) protocol.

Building
Requirements
Windows
GCC 10 or newer
MinGW-w64
MSYS2 UCRT64 or w64devkit recommended
C++20 support
Build commands
bat
build.bat


Build optimized for the machine on which it is compiled using -march=native.

bat
build.bat portable


Build a portable version targeting AVX2/BMI2-compatible CPUs using -march=haswell.

bat
buildxneon.bat


Build using the additional SIMD configuration specified by this script.

The build script automatically searches for a C++20-compatible g++ compiler.

Alternatively, specify the compiler manually:

bat
set CXX=C:\path\to\g++.exe


Link-time optimization (LTO) is enabled when supported by the compiler.

The resulting executable is:

text
transfo0429o.exe

NNUE Network Embedding

The neural network is stored in:

text
engine/quantised.bin


During compilation, the network is embedded directly into the executable using the assembler's .incbin directive.

This means:

No separate .bin file is normally required at runtime.
The executable contains its own NNUE network.
The engine can run as a standalone file.

If the embedded network is invalid, the engine falls back to searching for quantised.bin next to the executable.

To use a different network:

bat
set NET_BIN=engine\yournet.bin


Then run the build script.

Repository Layout
text
transfo0429o/
│
├── engine/
│   ├── board and position handling
│   ├── move generation
│   ├── search
│   ├── NNUE evaluation
│   └── other engine components
│
├── main.cpp
│
├── build.bat
├── buildxneon.bat
│
├── transfo0429o.exe
├── transfo0429o_avx2.exe
│
├── benchmark_test.exe
│
└── README.md

Evaluation (NNUE)

The engine uses a quantized NNUE network for position evaluation.

Network Architecture
Property	Value
Inputs	768 (12 piece types × 64 squares)
Perspective	Side to move / opponent
King buckets	10
King bucket mirroring	Horizontal mirroring on files e–h
Hidden layer	1024 neurons per perspective
Activation	SCReLU
Activation range	[0, 255]
Output buckets	8
Bucket selection	Based on piece count
Weight format	int16
QA	255
QB	64
Output scale	400
Accumulator	Incremental updates
Refresh mechanism	Per-king-bucket refresh caches
SIMD	AVX2
Network Provenance

The NNUE network was trained from scratch by the author.

Trainer: Bullet (3_input_buckets.rs)
Training data: Leela Chess Zero Test80 public dataset.
Network: Original author-trained network.
Stockfish dependency: None.

The network is not a Stockfish network and is not derived from one.

Search and Other Features
Search Algorithm

The engine uses alpha-beta search with several enhancements:

Principal Variation Search (PVS)
Iterative deepening
Aspiration windows
Transposition table
Multithreaded Lazy SMP
Pruning and Reductions
Null-move pruning
Late Move Reductions (LMR)
Futility pruning
Late move pruning
Singular extensions
Move Ordering
History heuristic
Killer moves
Static Exchange Evaluation (SEE)
Time Management

The engine includes configurable time-management overhead and UCI time controls.

Multithreading

The engine implements Lazy SMP, allowing multiple search threads to work on the same position.

The default configuration uses four threads.

UCI Options

The engine exposes the following UCI configuration options.

Option	Type	Default	Minimum	Maximum
EvalFile	String	Embedded	—	—
Hash	Spin	64 MB	1	65536
Threads	Spin	4	1	64
MoveOverhead	Spin	30	0	5000
ThreadVoting	Check	false	—	—
Clear Hash	Button	—	—	—
UseNullMove	Check	true	—	—
UseLMR	Check	true	—	—
UseFutilityPruning	Check	true	—	—
UseLateMovePruning	Check	true	—	—
UseAspiration	Check	true	—	—
LMRScale	Spin	98	25	300
NullMoveReduction	Spin	1	1	5
FutilityMargin	Spin	118	0	500
LateMoveFutilityMargin	Spin	98	0	500
AspirationWindow	Spin	70	10	500
AspirationDepth	Spin	2	2	10
NullMoveMargin	Spin	200	0	500
DeltaBaseMargin	Spin	200	0	500
DeltaPieceMargin	Spin	900	0	2000
UseSingularExt	Check	true	—	—
SEMinDepth	Spin	8	1	20
SEBetaMargin	Spin	30	0	200
SEDoubleMargin	Spin	60	0	300
SEDoubleLimit	Spin	2	0	5
Performance

The following results were obtained using the author's benchmark executable.

Metric	Result
Reported Elo	2691
Average search NPS	~2.02 million
Peak search NPS	~3.28 million
Search depth	18
Default Hash	64 MB
Default Threads	4

Performance depends on CPU architecture, position complexity, hash size, and thread count.

Search Benchmark

Configuration:

Threads: 4
Hash: 64 MB
Evaluation: NNUE
Search depth: 18
Available hardware threads: 4
Position	Depth	Search Time	Total Nodes	Search NPS
Starting position	18	8.75 s	11,181,992	1,278,480
Middlegame position	18	8.15 s	12,166,109	1,493,107
Endgame position	18	6.99 s	22,918,548	3,280,542

Average search speed: approximately 2.02 million NPS.

Evaluation Benchmark
Position	Operations/sec
Starting position	3,401,686
Middlegame position	3,507,335
Endgame position	3,328,005

Average evaluation time was approximately 0.29 microseconds per operation.

Move Generation Benchmark
Position	Moves generated/sec
Starting position	76,994,219
Middlegame position	117,064,679
Endgame position	29,265,934
Additional Benchmarks
Test	Starting	Middlegame	Endgame
Position hashing (ops/sec)	18.18M	18.23M	18.48M
Check detection (ops/sec)	21.56M	32.42M	33.32M
Make/unmake (ops/sec)	32.58M	43.55M	36.32M
Perft depth 4 (NPS)	9.30M	13.87M	5.98M

All three benchmark positions completed successfully.

Benchmark figures are from the author's system and are not independent hardware comparisons.

Testing

Testing and development are ongoing.

Current testing includes:

UCI protocol testing
Perft testing
Move generation benchmarks
Position evaluation benchmarks
Search benchmarks
Starting position testing
Middlegame testing
Endgame testing
Rating Lists
CCRL: Not yet tested.
IJCCRL: Submitted for the Original UCI Track.

The reported 2691 Elo is an author-reported rating and should not be interpreted as an official CCRL or IJCCRL rating.

Credits and Acknowledgements

Special thanks to the developers and contributors of:

Bullet – NNUE training framework.
Leela Chess Zero – Test80 public dataset used for training.

Additional thanks to the open-source chess programming community.

Author

Ranjeet Chaudhary

Developer of transfo0429o chess engine.

License

License information will be added separately.