# Chess Engine

Modern C++ bitboard chess engine with a UCI interface, iterative-deepening search, and supporting tooling (perft driver, automated tests, transposition-table utilities).

## Features

- **Complete rule set**: legal move generation, promotions, castling, en passant, draw rules (50-move, repetition).
- **Bitboard move generation** backed by precomputed tables and magic-bitboard style sliding attacks.
- **Search**: iterative-deepening alpha-beta with killer moves, MVV-LVA ordering, quiescence, and a transposition table (configurable hash size).
- **UCI protocol support**: works with GUIs such as CuteChess or Banksia by speaking the standard `uci/isready/position/go` command set. Search runs on a worker thread and supports both time and node limits.
- **Perft / benchmarking**: dedicated binary validates move-generation correctness and reports speed.

## Project Layout

```
├── bitboard.{h,cpp}      # Magic-bitboard helpers
├── board.{h,cpp}         # Bitboard representation + hashing helpers
├── engine.cpp            # UCI front-end and search control
├── evaluation.{h,cpp}    # Material + piece-square evaluation
├── game.{h,cpp}          # Game state, legality checks, repetition
├── main.cpp              # Small regression tests
├── move.{h,cpp}          # Move encoding helpers
├── movetables.{h,cpp}    # Pre-generated king/knight/pawn moves + Zobrist
├── perft.cpp             # Perft driver
├── search.{h,cpp}        # Alpha-beta + quiescence search
├── transposition.{h,cpp} # Zobrist TT
├── types.h               # Fundamental typedefs and constants
└── Makefile              # Build targets for engine/perft/tests
```

## Building

### Prerequisites
- A C++17 compiler (tested with g++).
- `make`.

### Targets
```bash
make          # builds both engine and perft
make engine   # engine only
make perft    # perft driver only
make tests    # automated regression tests
make clean    # remove binaries/objects
```

`Makefile` defaults to `-O3 -std=c++17 -Wall -Wextra -pedantic`. Override `CXXFLAGS` on the command line if you need custom settings (e.g. `make CXXFLAGS='-std=c++20 -O2'`).

## Running the UCI Engine

Launch the binary and speak standard UCI commands (either manually or via a GUI):

```bash
./engine
uci
isready
position startpos moves e2e4 e7e5 g1f3
go wtime 300000 btime 300000
# ... wait for "bestmove" ...
stop        # optional early stop
quit
```

### Common commands
- `uci` – prints engine/author info and supported options (`Hash` size).
- `isready` – waits for the engine to finish any outstanding work and replies `readyok`.
- `ucinewgame` – reset internal state + clear TT.
- `position startpos | fen <...> [moves ...]` – set the current game.
- `go [wtime/btime/winc/binc/movetime/depth/nodes/searchmoves ...]` – start searching with time or node constraints. Search runs asynchronously; use `stop` to cut it off.
- `setoption name Hash value 256` – resize the transposition table (in MB) between searches.

### Using With a GUI
Point your GUI at the `engine` binary and let it handle the command exchange. Only the UCI commands above are required; unsupported commands print a human-readable info message instead of crashing.

## Perft & Benchmarks

Build the perft tool (`make perft`) and run it directly:

```bash
./perft
```

By default, `perft` now exits with a non-zero code if reference perft checks fail. To run the move-by-move benchmark breakdown after checks pass:

```bash
./perft --bench
```

By default it:
1. Verifies two standard positions (depth 5 & depth 4).
2. Runs a per-move breakdown for depth 4 from the KBNN vs rook test position.

Compare against the reference starting-position perft values:

| Depth | Nodes     |
|-------|-----------|
| 1     | 20        |
| 2     | 400       |
| 3     | 8,902     |
| 4     | 197,281   |
| 5     | 4,865,609 |

Modify `perft.cpp` to plug in custom FENs or depths when debugging move generation.

## Engine Matches (SPRT, Stockfish)

`testing/match.py` (Python 3, stdlib only) runs matches through [fastchess](https://github.com/Disservin/fastchess).
Use `py -3` on Windows, `python3` on macOS.

```bash
python3 testing/match.py setup                    # one-time: fastchess, Stockfish, 8moves_v3 book
python3 testing/match.py dev HEAD                 # working tree vs last commit, SPRT [0, 10] nElo
python3 testing/match.py dev main --tc 10+0.1     # working tree vs another branch
python3 testing/match.py dev sf:1500 --games 200  # vs Stockfish with UCI_Elo 1500 (min 1320)
python3 testing/match.py dev sf:skill3            # vs Stockfish Skill Level 3 (weaker than 1320)
python3 testing/match.py dev path/to/engine.exe   # any UCI engine; append ,Name=Value for options
```

`dev` builds the working tree; any other name that isn't a file is treated as a git ref, built in a
temporary worktree and cached by commit hash. Builds, tools and results (`games.pgn`, `log.txt`) go
to `testing/match_data/` (git-ignored). Run `match.py --help` for all flags; arguments after `--` go
to fastchess unchanged.

## Technical Notes

### Move Representation
- 32-bit packed value (`Move` = `U32`):
  - bits 0–5: `to` square
  - bits 6–11: `from` square
  - bits 12–15: move flags (quiet/double push/castles/captures/promotions)
  - bits 16–19: captured piece, to simplify unmake

### Board Representation
- Layered bitboards: one per piece type + color occupancy masks.
- Compact 16-bit `gameInfo` stores turn (bit 0), castling rights (1–4), half-move clock (5–11, saturates at 127) and en-passant flag + file (12–15).
- Zobrist hashing via `MoveTables::zobrist*` seeds; hashing is updated incrementally on every make/unmake.

### Search
- Iterative-deepening alpha-beta with aspiration-style move ordering (hash move, captures, killer moves, center bias).
- Quiescence search over captures, with full check evasions (and mate detection) when in check.
- Repetitions inside the search tree and 50-move draws are scored as draws before the TT is probed.
- Killer-table and MVV-LVA heuristics.
- Transposition table with configurable size and three entry types (exact/lower/upper).
- Cooperative time control: node/time limits + async stop requests for responsive GUI interaction.

## Future Improvements

- [ ] Opening book + repetition-aware time management
- [ ] Endgame tablebases
- [ ] Stronger evaluation (piece-square tuning, mobility terms)
- [ ] Parallel search / lazy SMP

## Automated Tests

Use the dedicated `tests` binary for regression coverage (perft checks, move/unmove invariants, hash consistency, and rule edge cases):

```bash
make tests
./tests
```

---

**Built by [mackrabeau](https://github.com/mackrabeau)** — contributions and engine-vs-engine results are welcome!
