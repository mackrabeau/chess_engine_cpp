# Chess Engine

C++17 bitboard chess engine with a UCI interface and iterative-deepening alpha-beta search, plus
tooling for move-generation checks (perft), regression tests, a search/speed benchmark, and
engine-vs-engine matches (SPRT, Stockfish).

## Features

- **Complete rules**: legal move generation including castling, en passant (with the horizontal-pin
  edge case) and promotions; draws by 50-move rule, repetition, insufficient material and stalemate.
- **Bitboard move generation**: magic bitboards for sliders, precomputed king/knight/pawn tables,
  pins computed once per generation, incremental Zobrist hashing on make/unmake.
- **Search**: iterative-deepening alpha-beta with quiescence search, TT move / MVV-LVA / killer
  move ordering, and a bucketed transposition table.
- **Evaluation**: material plus piece-square tables (to be rewritten).
- **UCI**: works with GUIs (CuteChess, Banksia, ...) and match runners. Search runs on a worker
  thread and supports time, depth and node limits.

## Project Layout

```
├── bitboard.{h,cpp}      # Magic-bitboard sliding attacks
├── board.{h,cpp}         # Bitboard position, piece/occupancy boards, Zobrist hash
├── engine.cpp            # UCI front end, time management, search thread
├── evaluation.{h,cpp}    # Material + piece-square evaluation
├── game.{h,cpp}          # Move generation, make/unmake, history, draw detection
├── move.{h,cpp}          # Move encoding helpers
├── movetables.{h,cpp}    # Precomputed king/knight/pawn moves, Zobrist keys
├── search.{h,cpp}        # Alpha-beta, quiescence, move ordering, killers
├── transposition.{h,cpp} # Transposition table
├── types.h               # Typedefs, constants, piece-square tables
├── perft.cpp             # Perft verification driver
├── main.cpp              # Old debug driver (not built by the Makefile)
├── Makefile
└── testing/
    ├── test_runner.cpp   # `tests` binary
    ├── test_config.h     # Test FENs and perft cases
    ├── bench.cpp         # `bench` binary
    └── match.py          # Engine-vs-engine matches via fastchess
```

## Building

Needs a C++17 compiler and make. Tested with clang/libc++ on macOS and MinGW g++ 13 on Windows
(where make is `mingw32-make`).

```bash
make          # engine, perft, tests, bench
make engine   # just the UCI engine
make clean    # remove binaries and objects
```

Flags default to `-std=c++17 -O3 -Wall -Wextra -pedantic`; override with e.g.
`make CXXFLAGS='-std=c++17 -O2 -g'`. On Windows the binaries are linked statically, so they run
without MinGW's DLLs on PATH.

## Running the UCI Engine

```bash
./engine
uci
isready
position startpos moves e2e4 e7e5 g1f3
go wtime 300000 btime 300000 winc 2000 binc 2000
# ... prints "info depth ..." lines, then "bestmove ..."
quit
```

Supported commands:
- `uci`: engine id and options. The only option is `Hash` (MB, default 64, range 4-4096).
- `isready`: replies `readyok`.
- `ucinewgame`: resets the game and clears the transposition table.
- `position startpos | fen <fen> [moves ...]`
- `go` with `wtime btime winc binc movestogo movetime depth nodes infinite searchmoves`. Without
  `movestogo` the engine budgets 1/30 of its remaining time plus the increment per move.
  `ponder` and `mate` are not supported.
- `stop`, `quit`, `setoption name Hash value <MB>`.

Unknown commands print an `info string` message instead of failing.

## Testing

Run these after changes:

| Change to | Run |
|---|---|
| Move generation, make/unmake | `./perft` and `./tests` |
| Search, evaluation, TT | `./bench 5` |
| Anything meant to gain strength | `testing/match.py` (SPRT) |

### Perft

```bash
./perft           # 5 standard positions, exits non-zero on any mismatch
./perft --bench   # then a per-move breakdown of kiwipete at depth 4
```

The positions are the start position (depth 5, 4,865,609 nodes), kiwipete (d4), and the standard
positions 3 (d6), 4 (d5) and 5 (d4) from the Chess Programming Wiki. Edit `perft.cpp` to add others.

### Tests

```bash
./tests
```

Covers checkmate/stalemate detection, special moves, insufficient material, draw rules, terminal game
states, make/unmake and hash invariants, and perft reference counts.

### Bench

```bash
./bench 5         # search depth for section 3 (default 5)
```

Reports perft throughput, the cost per call of move generation, evaluation and make/unmake, node
counts and time for a fixed-depth search of four positions, and correctness probes. Every probe line
should read `[ ok ]`; a `[BUG ]` line is a regression.

### Engine Matches (SPRT, Stockfish)

`testing/match.py` (Python 3, stdlib only) runs matches through
[fastchess](https://github.com/Disservin/fastchess). Use `py -3` on Windows, `python3` on macOS.

```bash
python3 testing/match.py setup                    # one-time: fastchess, Stockfish, 8moves_v3 book
python3 testing/match.py dev HEAD                 # working tree vs last commit, SPRT [0, 10] nElo
python3 testing/match.py dev main --tc 10+0.1     # working tree vs another branch
python3 testing/match.py dev sf:1500 --games 200  # vs Stockfish with UCI_Elo 1500 (min 1320)
python3 testing/match.py dev sf:skill3            # vs Stockfish Skill Level 3 (weaker than 1320)
python3 testing/match.py dev path/to/engine.exe   # any UCI engine; append ,Name=Value for options
```

`dev` builds the working tree; any other name that isn't a file is treated as a git ref, built in a
temporary worktree and cached by commit hash. Builds, tools and results (`games.pgn`, `log.txt`,
fastchess's `config.json`) go to `testing/match_data/` (git-ignored). Run `match.py --help` for all
flags; arguments after `--` go to fastchess unchanged. A SPRT at the default 8+0.08 time control can
take hours, so run it in your own terminal.

fastchess warns "Bestmove does not match beginning of last PV" a few times per game. That's expected:
when time runs out the engine plays the best move from the unfinished iteration, but only prints
`info` for finished ones. The script hides these warnings on screen; they stay in `log.txt`.

## Technical Notes

### Move Representation
`Move` is a 32-bit value: `to` square (bits 0-5), `from` square (6-11), flags (12-15: quiet, double
push, castles, captures, promotions) and the captured piece (16-19) for unmake. Square 0 is a1, 63 is h8.

### Board Representation
- `pieceBB[8]`: black and white occupancy, then one board per piece type.
- 16-bit `gameInfo`: side to move (bit 0), castling rights (1-4), half-move clock (5-11, saturates at
  127), en passant flag and file (12-15).
- The Zobrist hash is updated incrementally on every make/unmake.

### Search
- Iterative deepening. The root uses a full window, raises alpha as moves finish and searches the
  previous best move first. If time runs out mid-iteration, the best move among the root moves that
  finished is kept.
- Move ordering: TT move, captures by MVV-LVA, two killer moves per ply, then quiet moves to the
  centre squares.
- Quiescence search over captures, with full check evasions (and mate detection) when in check.
- Repetitions (a single repeat counts), the 50-move rule and insufficient material are scored as
  draws before the TT is probed.
- Transposition table: 16-byte entries in 4-entry (64-byte) buckets, exact/lower/upper bounds, mate
  scores stored relative to the node, and a 6-bit generation so entries from earlier searches are
  replaced first.

## Future Improvements

- [ ] Stronger evaluation (tapered king tables, pawn structure, mobility, king safety), then a
      neural network evaluation (NNUE) trained with reinforcement learning / self-play
- [ ] Opening book
- [ ] Search pruning: null move, late move reductions, PVS / aspiration windows
- [ ] Better time management
- [ ] Endgame tablebases
- [ ] Parallel search (lazy SMP)

---

**Built by [mackrabeau](https://github.com/mackrabeau)**
