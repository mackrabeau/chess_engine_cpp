# Mistakes log

Entries that have become rules in CLAUDE.md / CLAUDE.local.md / ~/.claude/CLAUDE.md are removed from here.

## 2026-12-06
- **Off-by-two in a new guard** (`isRepetition`): I wrote `2 * (occurrences - 1)` for the minimum plies, but
  a repeat needs 4 plies (both sides move out and back). I caught it while tracing a test by hand. Cause: I wrote
  the comment ("needs at least 4 plies") and the code separately. Avoid: before moving on from a new
  early-return guard, plug in the smallest real case.
- **Stricter search exposed hidden movegen bugs late.** The new qsearch calls `isInCheck()`, which
  segfaulted on a king captured through an illegal en passant. Perft only covered 2 positions, so two en
  passant bugs had gone unnoticed. Cost: a debug detour in the middle of the search rewrite. Avoid: when a review
  says "movegen is correct", check that perft covers the standard positions 1-5 first (they do now).
- **No checkpoints in a 19-file change.** Movegen fixes, the draw/clock fixes and the search rewrite all
  landed as one uncommitted diff. Commits need the user's go-ahead, so next time ask up front whether to
  commit after each green step.
