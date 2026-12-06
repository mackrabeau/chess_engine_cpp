// Performance + sanity benchmark for the engine core (movegen, make/unmake, search).
// Build: make bench   Run: ./bench [maxDepth]
//
// Sections:
//   1. perft throughput, with and without bulk counting at the leaves
//   2. cost per call of the operations the search does at every node
//   3. fixed-depth search: nodes, time, NPS, TT hit rate
//   4. search correctness probes (horizon mate, mate distance, stop handling, repetition)
//   5. sanity probes (eval orientation, 50-move clock, terminal detection)

#include "../board.h"
#include "../game.h"
#include "../move.h"
#include "../evaluation.h"
#include "../search.h"
#include "../transposition.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using Clock = std::chrono::steady_clock;

namespace {

const std::vector<std::pair<std::string, std::string>> kPositions = {
    {"startpos", "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"},
    {"kiwipete", "r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1"},
    {"middlegame", "r1bq1rk1/pp2bppp/2n1pn2/3p4/2PP4/2N1PN2/PP3PPP/R2QKB1R w KQ - 0 8"},
    {"endgame", "8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1"},
};

double msSince(Clock::time_point t0) {
    return std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
}

volatile long long g_sink = 0; // keeps the optimiser from deleting timed loops

// perft that makes/unmakes every leaf move (closer to what search does)
long long perftFull(Game& game, int depth) {
    if (depth == 0) return 1;
    MovesStruct moves = game.generateAllLegalMoves();
    long long nodes = 0;
    for (int i = 0; i < moves.getNumMoves(); ++i) {
        game.pushMove(moves.getMove(i));
        nodes += perftFull(game, depth - 1);
        game.popMove();
    }
    return nodes;
}

long long perftBulk(Game& game, int depth) {
    MovesStruct moves = game.generateAllLegalMoves();
    if (depth == 1) return moves.getNumMoves();
    long long nodes = 0;
    for (int i = 0; i < moves.getNumMoves(); ++i) {
        game.pushMove(moves.getMove(i));
        nodes += perftBulk(game, depth - 1);
        game.popMove();
    }
    return nodes;
}

void sectionPerft() {
    std::printf("\n== 1. perft throughput (kiwipete d4, 4085603 nodes) ==\n");
    const std::string fen = kPositions[1].second;
    for (int bulk = 1; bulk >= 0; --bulk) {
        Game game(fen);
        game.enableFastMode();
        auto t0 = Clock::now();
        long long n = bulk ? perftBulk(game, 4) : perftFull(game, 4);
        double ms = msSince(t0);
        std::printf("  %-28s nodes=%lld  %.0f ms  %.1f Mnps %s\n",
                    bulk ? "bulk-counted leaves" : "make/unmake every leaf",
                    n, ms, n / ms / 1000.0, n == 4085603 ? "" : "  <-- WRONG COUNT");
    }
}

// Collect a realistic set of positions by walking the tree a few plies.
void collect(Game& game, int depth, std::vector<std::string>& out, size_t cap) {
    if (out.size() >= cap) return;
    out.push_back(game.board.toString());
    if (depth == 0) return;
    MovesStruct moves = game.generateAllLegalMoves();
    for (int i = 0; i < moves.getNumMoves() && out.size() < cap; i += 3) {
        game.pushMove(moves.getMove(i));
        collect(game, depth - 1, out, cap);
        game.popMove();
    }
}

template <typename F>
double nsPerCall(std::vector<Game*>& games, int reps, F fn) {
    auto t0 = Clock::now();
    for (int r = 0; r < reps; ++r)
        for (Game* g : games) fn(*g);
    return msSince(t0) * 1e6 / (double(reps) * games.size());
}

void sectionPerNodeCosts() {
    std::printf("\n== 2. cost per call (avg over ~2000 positions from all test FENs) ==\n");
    std::vector<std::string> fens;
    for (auto& [name, fen] : kPositions) {
        Game g(fen);
        g.enableFastMode();
        collect(g, 3, fens, fens.size() + 500);
    }
    std::vector<Game*> games;
    for (auto& f : fens) { games.push_back(new Game(f)); games.back()->enableFastMode(); }
    const int reps = 200;

    double tGen = nsPerCall(games, reps, [](Game& g) { g_sink += g.generateAllLegalMoves().count; });
    double tCap = nsPerCall(games, reps, [](Game& g) { g_sink += g.generateAllLegalMoves(true).count; });
    double tChk = nsPerCall(games, reps, [](Game& g) { g_sink += g.isInCheck(); });
    double tEval = nsPerCall(games, reps, [](Game& g) { g_sink += evalForSide(g); });
    double tDraw = nsPerCall(games, reps, [](Game& g) { g.invalidateGameState(); g_sink += g.isDrawByRule(); });
    double tMake = nsPerCall(games, reps, [](Game& g) {
        // first legal move; cost includes nothing but push+pop
        static thread_local Move m; m = MOVE_NONE;
        MovesStruct ms = g.generateAllLegalMoves();
        if (ms.count) { m = ms.moveList[0]; }
        if (m != MOVE_NONE) { g.pushMove(m); g.popMove(); }
    }) - tGen;

    std::printf("  generateAllLegalMoves()      %7.1f ns\n", tGen);
    std::printf("  generateAllLegalMoves(true)  %7.1f ns   (captures only, used by qsearch)\n", tCap);
    std::printf("  isInCheck()                  %7.1f ns\n", tChk);
    std::printf("  evalForSide()                %7.1f ns\n", tEval);
    std::printf("  isDrawByRule()               %7.1f ns\n", tDraw);
    std::printf("  pushMove()+popMove()         %7.1f ns\n", tMake);
    for (Game* g : games) delete g;
}

struct SearchStats { long long nodes; double ms; long long ttHits; long long ttProbes; Move best; int score; };

void prepareSearch(int64_t nodeLimit = -1) {
    g_transpositionTable.clear();
    resetSearchStats();
    resetStopSearchFlag();
    setNodeLimit(nodeLimit);
    g_timeLimit = 1000L * 600;
    g_searchStartTime = Clock::now();
}

// iterative deepening exactly as engine.cpp runs it
SearchStats runSearch(Game& game, int depth, int64_t nodeLimit = -1) {
    prepareSearch(nodeLimit);
    auto t0 = Clock::now();
    Move best = MOVE_NONE;
    int bestScore = 0;
    for (int d = 1; d <= depth; ++d) {
        int score = 0;
        Move m = searchAtDepth(game, d, nullptr, &score);
        if (m != MOVE_NONE) { best = m; bestScore = score; }
        if (isTimeUp()) break;
    }
    setNodeLimit(-1);
    return {(long long)g_nodeCount, msSince(t0), (long long)g_ttHits, (long long)g_ttProbes, best, bestScore};
}

SearchStats runSearch(const std::string& fen, int depth) {
    Game game(fen);
    game.enableFastMode();
    return runSearch(game, depth);
}

void sectionSearch(int maxDepth) {
    std::printf("\n== 3. iterative deepening via searchAtDepth (as the engine runs it) ==\n");
    std::printf("  %-11s %5s %12s %10s %8s %7s %6s %s\n", "position", "depth", "nodes", "ms", "knps", "TT%", "score", "best");
    for (auto& [name, fen] : kPositions) {
        SearchStats s = runSearch(fen, maxDepth);
        std::printf("  %-11s %5d %12lld %10.0f %8.0f %6.1f%% %6d %s\n", name.c_str(), maxDepth, s.nodes, s.ms,
                    s.ms > 0 ? s.nodes / s.ms : 0.0, s.ttProbes ? 100.0 * s.ttHits / s.ttProbes : 0.0, s.score,
                    moveToString(s.best).c_str());
    }
}

void report(bool ok, const char* what) { std::printf("  [%s] %s\n", ok ? " ok " : "BUG ", what); }

bool playMoves(Game& g, const std::vector<std::string>& moves) {
    for (const auto& s : moves) {
        MovesStruct ms = g.generateAllLegalMoves();
        bool done = false;
        for (int k = 0; k < ms.count && !done; ++k)
            if (moveToString(ms.moveList[k]) == s) { g.pushMove(ms.moveList[k]); done = true; }
        if (!done) return false;
    }
    return true;
}

bool isLegalIn(Game& g, Move m) {
    MovesStruct ms = g.generateAllLegalMoves();
    for (int k = 0; k < ms.count; ++k) if (ms.moveList[k] == m) return true;
    return false;
}

void sectionSearchProbes() {
    std::printf("\n== 4. search correctness probes ==\n");

    // Mate found at the horizon: depth 1 means the reply is only seen by quiescence,
    // which must detect that the side in check has no evasions.
    {
        Game g("6k1/5ppp/8/8/8/8/8/R5K1 w - - 0 1"); // Ra8#
        g.enableFastMode();
        prepareSearch();
        int score = 0;
        Move m = searchAtDepth(g, 1, nullptr, &score);
        std::printf("  back-rank mate, depth 1: %s score=%d\n", moveToString(m).c_str(), score);
        report(moveToString(m) == "a1a8" && score == MATE_VALUE - 1, "depth-1 search sees mate-in-1 (quiescence handles check)");
    }

    // Mate distance must stay the same at every depth once found (TT mate-score conversion).
    {
        Game g("kbK5/pp6/1P6/8/8/8/8/R7 w - - 0 1"); // 1.Ra6 bxa6 2.b7#
        g.enableFastMode();
        prepareSearch();
        bool ok = true;
        std::string seen;
        for (int d = 1; d <= 7; ++d) {
            int score = 0;
            Move m = searchAtDepth(g, d, nullptr, &score);
            seen += " d" + std::to_string(d) + "=" + moveToString(m) + "/" + std::to_string(score);
            if (d >= 3 && (score != MATE_VALUE - 3 || moveToString(m) != "a1a6")) ok = false;
        }
        std::printf(" %s\n", seen.c_str());
        report(ok, "mate-in-2 reported as MATE_VALUE-3 with a1a6 at every depth >= 3");
    }

    // Stopped searches still return a legal move.
    {
        Game g(kPositions[1].second);
        g.enableFastMode();
        SearchStats s = runSearch(g, 20, 20000);
        std::printf("  node limit 20000: stopped after %lld nodes, best=%s\n", s.nodes, moveToString(s.best).c_str());
        report(s.best != MOVE_NONE && isLegalIn(g, s.best), "search stopped by node limit returns a legal move");
    }

    // Repetition detection across the game history (linked list) and search stack.
    {
        Game g("K6k/8/8/8/8/8/8/1N4n1 w - - 0 1");
        playMoves(g, {"b1c3", "g1f3"});
        g.enableFastMode();
        playMoves(g, {"c3b1", "f3g1"});
        report(g.isRepetition(2) && !g.isThreefoldRepetition(), "twofold repetition seen across game history + search stack");
        playMoves(g, {"b1c3", "g1f3", "c3b1", "f3g1"});
        report(g.isThreefoldRepetition(), "threefold repetition after two knight cycles");
    }

    // A side that is lost but can repeat should score the line as a draw.
    {
        // after the knight shuffle the start position recurs, so the repeating move must score 0
        // even though black is a queen up (B5: draw check runs before the TT probe).
        Game g("K6k/8/8/8/8/8/4q3/1N4n1 w - - 0 1");
        playMoves(g, {"b1c3", "g1f3", "c3b1"});
        g.enableFastMode();
        prepareSearch();
        Move rep = MOVE_NONE;
        MovesStruct ms = g.generateAllLegalMoves();
        for (int k = 0; k < ms.count; ++k) if (moveToString(ms.moveList[k]) == "f3g1") rep = ms.moveList[k];
        g.pushMove(rep);
        int s = -alphabeta(-MATE_VALUE, MATE_VALUE, 3, g, 1);
        g.popMove();
        std::printf("  score of repeating move f3g1 (black up a queen): %d\n", s);
        report(s == 0, "repeating move scores as a draw in search");
    }
}

void sectionSanity() {
    std::printf("\n== 5. sanity probes ==\n");

    // Eval orientation: square 0 is a1. A sane PST makes 1.e4 better than not moving.
    {
        Game g("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
        int start = evaluateBoard(g.board);
        Game e4("rnbqkbnr/pppppppp/8/8/4P3/8/PPPP1PPP/RNBQKBNR b KQkq - 0 1");
        int afterE4 = evaluateBoard(e4.board);
        std::printf("  eval(start)=%d  eval(after 1.e4)=%d  (white-perspective)\n", start, afterE4);
        report(afterE4 > start, "PST: 1.e4 should not score worse than the start position");
        // a white pawn on e7 (about to promote) must score more than one on e2
        Game pe7("4k3/4P3/8/8/8/8/8/4K3 w - - 0 1"), pe2("4k3/8/8/8/8/8/4P3/4K3 w - - 0 1");
        std::printf("  eval(white pawn e7)=%d  eval(white pawn e2)=%d\n", evaluateBoard(pe7.board), evaluateBoard(pe2.board));
        report(evaluateBoard(pe7.board) > evaluateBoard(pe2.board), "PST orientation: advanced white pawn scores higher");
        // symmetry: mirrored position with colours swapped must evaluate to the negation
        Game mir("4k3/4p3/8/8/8/8/8/4K3 b - - 0 1"); // pe2 mirrored, colours swapped
        report(evaluateBoard(mir.board) == -evaluateBoard(pe2.board), "eval is colour-symmetric (mirrored position negates)");
    }

    // Halfmove clock / 50-move rule: shuffle knights for 100 plies with no capture or pawn move.
    {
        Game g("K6k/8/8/8/8/8/8/1N4n1 w - - 0 1");
        const char* cycle[4] = {"b1c3", "g1f3", "c3b1", "f3g1"};
        int plies = 0;
        for (int i = 0; i < 100; ++i) {
            MovesStruct ms = g.generateAllLegalMoves();
            bool done = false;
            for (int k = 0; k < ms.count && !done; ++k)
                if (moveToString(ms.moveList[k]) == cycle[i % 4]) { g.pushMove(ms.moveList[k]); done = true; ++plies; }
            if (!done) break;
        }
        std::printf("  after %d quiet plies: getHalfMoveClock()=%d  isFiftyMoveRule()=%d\n",
                    plies, g.board.getHalfMoveClock(), (int)g.isFiftyMoveRule());
        report(g.board.getHalfMoveClock() == plies, "halfmove clock counts plies");
        report(g.isFiftyMoveRule(), "50-move rule fires after 100 quiet plies");
    }

    // Terminal detection (getGameState -> hasAnyLegalMove)
    {
        Game mate("rnb1kbnr/pppp1ppp/8/4p3/6Pq/5P2/PPPPP2P/RNBQKBNR w KQkq - 0 3"); // fool's mate, white mated
        report(mate.generateAllLegalMoves().count == 0, "generateAllLegalMoves: fool's mate has 0 moves");
        report(mate.isPositionTerminal(), "isPositionTerminal: fool's mate is terminal");

        Game stale("7k/4N1r1/8/6N1/8/8/8/B1K5 b - - 0 1"); // only black piece is a rook pinned on a diagonal
        report(stale.generateAllLegalMoves().count == 0, "generateAllLegalMoves: pinned-rook stalemate has 0 moves");
        report(stale.isPositionTerminal(), "isPositionTerminal: pinned-rook stalemate is terminal");
        report(stale.getGameState() == STALEMATE, "getGameState() reports STALEMATE");
    }
}

} // namespace

int main(int argc, char** argv) {
    MoveTables::instance().init();
    int depth = argc > 1 ? std::atoi(argv[1]) : 5;
    sectionSanity();
    sectionPerft();
    sectionPerNodeCosts();
    sectionSearch(depth);
    sectionSearchProbes();
    std::printf("\n(sink=%lld)\n", (long long)g_sink);
    return 0;
}
