#ifndef SEARCH_H
#define SEARCH_H

#include "evaluation.h"
#include "transposition.h"
#include <vector>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>

const int MATE_VALUE = 30000;
const int MATE_THRESHOLD = 29000;
const int STALEMATE_VALUE = 0;

const int MAX_SEARCH_DEPTH = 50;
// hard cap on ply from the root, quiescence included; must stay below Game::MAX_GAME_HISTORY
const int MAX_PLY = 128;

extern int64_t g_nodeCount;
extern int64_t g_ttHits;
extern int64_t g_ttProbes;

extern std::chrono::steady_clock::time_point g_searchStartTime;
extern long g_timeLimit;      // ms
extern int64_t g_nodeLimit;   // <= 0 means no limit

extern Move killerMoves[MAX_PLY][2];

using namespace evaluation;

// true once the search has been told to stop (time, node limit or UCI stop).
// Scores returned after this point are meaningless and must not be stored or used.
bool isTimeUp();
void requestStopSearch();
void resetStopSearchFlag();
bool isStopSearchRequested();
void setNodeLimit(int64_t limit);

// Searches the root to `depth`. Returns the best move among root moves whose search finished,
// or MOVE_NONE if the search was stopped before the first root move finished.
// `scoreOut` (optional) receives the score of the returned move, side-to-move perspective.
Move searchAtDepth(Game& game, int depth, const std::vector<Move>* rootFilter = nullptr, int* scoreOut = nullptr);
// allowNull = false right after a null move (no two null moves in a row)
int alphabeta(int alpha, int beta, int depth, Game& game, int ply, bool allowNull = true);
int quiescenceSearch(int alpha, int beta, Game& game, int ply);
void resetSearchStats();
void printSearchStats();

// Mate scores are root-relative in search (-MATE_VALUE + ply) and node-relative in the TT.
int scoreToTT(int score, int ply);
int scoreFromTT(int score, int ply);

static inline int evalForSide(const Game& game) {
    int whiteScore = evaluateBoard(game.board); // always white-perspective
    return (game.board.gameInfo & 1) ? whiteScore : -whiteScore;
}

#endif // SEARCH_H
