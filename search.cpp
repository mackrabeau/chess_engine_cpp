#include "search.h"
#include "transposition.h"
#include <chrono>
#include <iostream>
#include <vector>
#include <algorithm>
#include <atomic>

std::chrono::steady_clock::time_point g_searchStartTime;
long g_timeLimit = 20000;  // ms

int64_t g_nodeLimit = -1;
int64_t g_nodeCount = 0;
int64_t g_ttHits = 0;
int64_t g_ttProbes = 0;

Move killerMoves[MAX_PLY][2];

namespace {

std::atomic<bool> g_stopRequested(false);
// set once the search must stop; checked after every child returns
bool g_searchStopped = false;

const int INF = MATE_VALUE + 1;
const int DELTA_MARGIN = 900; // queen value: if even winning a queen can't reach alpha, give up

// move ordering scores
const int SCORE_TT_MOVE = 1000000;
const int SCORE_CAPTURE = 100000;
const int SCORE_KILLER_1 = 90000;
const int SCORE_KILLER_2 = 89000;
const int SCORE_PROMOTION = 80000;
const int SCORE_CASTLE = 70000;
const int SCORE_CENTER = 100;

void checkLimits() {
    if (g_stopRequested.load(std::memory_order_relaxed)) {
        g_searchStopped = true;
        return;
    }
    if (g_nodeLimit > 0 && g_nodeCount >= g_nodeLimit) {
        g_searchStopped = true;
        return;
    }
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - g_searchStartTime).count();
    if (elapsed > g_timeLimit) {
        g_searchStopped = true;
    }
}

// count a node and poll the clock every 1024 nodes; returns true if the search must stop
inline bool countNodeAndCheckStop() {
    ++g_nodeCount;
    if ((g_nodeCount & 1023) == 0) checkLimits();
    return g_searchStopped;
}

inline int mvvLva(const Game& game, Move move) {
    int victim = pieceScore(getCapturedPiece(move)) / 100;
    int attacker = pieceScore(game.board.getPieceType(getFrom(move))) / 100;
    return victim * 10 - attacker;
}

inline bool isKiller(Move move, int ply, int slot) {
    return ply < MAX_PLY && killerMoves[ply][slot] == move;
}

void storeKiller(Move move, int ply) {
    if (ply >= MAX_PLY) return;
    if (killerMoves[ply][0] != move) {
        killerMoves[ply][1] = killerMoves[ply][0];
        killerMoves[ply][0] = move;
    }
}

void scoreMoves(const Game& game, const MovesStruct& moves, int* scores, Move ttMove, int ply) {
    for (int i = 0; i < moves.count; ++i) {
        const Move move = moves.moveList[i];
        int s = 0;
        if (move == ttMove) {
            s = SCORE_TT_MOVE;
        } else if (getCapturedPiece(move) != nEmpty) {
            s = SCORE_CAPTURE + mvvLva(game, move);
        } else if (isKiller(move, ply, 0)) {
            s = SCORE_KILLER_1;
        } else if (isKiller(move, ply, 1)) {
            s = SCORE_KILLER_2;
        } else if (isPromotion(move) || isPromoCapture(move)) {
            s = SCORE_PROMOTION;
        } else if (isKingCastle(move) || isQueenCastle(move)) {
            s = SCORE_CASTLE;
        } else {
            const U8 to = getTo(move);
            if (to == 27 || to == 28 || to == 35 || to == 36) s = SCORE_CENTER; // d4 e4 d5 e5
        }
        scores[i] = s;
    }
}

// selection step: swap the best remaining move into slot `i` and return it.
// Cheaper than a full sort since most cutoffs happen on the first one or two moves.
inline Move pickNext(MovesStruct& moves, int* scores, int i) {
    int best = i;
    for (int j = i + 1; j < moves.count; ++j) {
        if (scores[j] > scores[best]) best = j;
    }
    if (best != i) {
        std::swap(moves.moveList[i], moves.moveList[best]);
        std::swap(scores[i], scores[best]);
    }
    return moves.moveList[i];
}

} // namespace

bool isTimeUp() {
    if (!g_searchStopped) checkLimits();
    return g_searchStopped;
}

void requestStopSearch() {
    g_stopRequested.store(true, std::memory_order_relaxed);
}

void resetStopSearchFlag() {
    g_stopRequested.store(false, std::memory_order_relaxed);
}

bool isStopSearchRequested() {
    return g_stopRequested.load(std::memory_order_relaxed);
}

void setNodeLimit(int64_t limit) {
    g_nodeLimit = limit;
}

void resetSearchStats() {
    g_nodeCount = 0;
    g_ttHits = 0;
    g_ttProbes = 0;
    g_searchStopped = false;

    for (int ply = 0; ply < MAX_PLY; ++ply) {
        killerMoves[ply][0] = MOVE_NONE;
        killerMoves[ply][1] = MOVE_NONE;
    }
}

void printSearchStats() {
    if (g_ttProbes > 0) {
        double hitRate = (double)g_ttHits / g_ttProbes * 100.0;
        std::cerr << "STATS: Nodes=" << g_nodeCount
                  << " TT=" << g_ttHits << "/" << g_ttProbes
                  << " (" << hitRate << "%)" << std::endl;
    }
}

// search scores are root-relative (mated at ply p = -MATE_VALUE + p); TT scores are node-relative
int scoreToTT(int score, int ply) {
    if (score > MATE_THRESHOLD) return score + ply;
    if (score < -MATE_THRESHOLD) return score - ply;
    return score;
}

int scoreFromTT(int score, int ply) {
    if (score > MATE_THRESHOLD) return score - ply;
    if (score < -MATE_THRESHOLD) return score + ply;
    return score;
}

int alphabeta(int alpha, int beta, int depth, Game& game, int ply) {
    // Draws first: a TT entry reached by another path doesn't know this position repeats here.
    // Inside the tree a single repetition counts as a draw (the side that could avoid it would).
    if (game.isFiftyMoveRule() || game.isRepetition(2) || game.isInsufficientMaterial()) {
        return STALEMATE_VALUE;
    }

    if (depth <= 0) return quiescenceSearch(alpha, beta, game, ply);

    if (countNodeAndCheckStop()) return 0;
    if (ply >= MAX_PLY) return evalForSide(game);

    const U64 hash = game.board.getHash();
    Move ttMove = MOVE_NONE;

    ++g_ttProbes;
    if (const TTEntry* entry = g_transpositionTable.probe(hash)) {
        ttMove = entry->bestMove;
        if (entry->depth >= depth) {
            const int ttScore = scoreFromTT(entry->score, ply);
            if (entry->flag == TT_EXACT ||
                (entry->flag == TT_LOWER && ttScore >= beta) ||
                (entry->flag == TT_UPPER && ttScore <= alpha)) {
                ++g_ttHits;
                return ttScore;
            }
        }
    }

    MovesStruct moves = game.generateAllLegalMoves();
    if (moves.count == 0) {
        return game.isInCheck() ? -MATE_VALUE + ply : STALEMATE_VALUE;
    }

    int scores[MAX_MOVES];
    scoreMoves(game, moves, scores, ttMove, ply);

    const int originalAlpha = alpha;
    int bestScore = -INF;
    Move bestMove = MOVE_NONE;

    for (int i = 0; i < moves.count; ++i) {
        const Move move = pickNext(moves, scores, i);

        game.pushMove(move);
        const int score = -alphabeta(-beta, -alpha, depth - 1, game, ply + 1);
        game.popMove();

        if (g_searchStopped) return 0; // partial result: don't store or use it

        if (score > bestScore) {
            bestScore = score;
            bestMove = move;
            if (score > alpha) {
                alpha = score;
                if (alpha >= beta) {
                    if (getCapturedPiece(move) == nEmpty) storeKiller(move, ply);
                    break;
                }
            }
        }
    }

    TTFlag flag = TT_EXACT;
    if (bestScore <= originalAlpha) flag = TT_UPPER;
    else if (bestScore >= beta) flag = TT_LOWER;
    g_transpositionTable.store(hash, scoreToTT(bestScore, ply), depth, flag, bestMove);

    return bestScore;
}

Move searchAtDepth(Game& game, int depth, const std::vector<Move>* rootFilter, int* scoreOut) {
    MovesStruct all = game.generateAllLegalMoves();
    MovesStruct moves;
    for (int i = 0; i < all.count; ++i) {
        const Move move = all.moveList[i];
        if (rootFilter && !rootFilter->empty() &&
            std::find(rootFilter->begin(), rootFilter->end(), move) == rootFilter->end()) {
            continue;
        }
        moves.addMove(move);
    }
    if (moves.count == 0) return MOVE_NONE;

    // The previous iteration stored its best move here, so it's searched first.
    const U64 hash = game.board.getHash();
    int scores[MAX_MOVES];
    scoreMoves(game, moves, scores, g_transpositionTable.getBestMove(hash), 0);

    int alpha = -INF;
    const int beta = INF;
    int bestScore = -INF;
    Move bestMove = MOVE_NONE;

    for (int i = 0; i < moves.count; ++i) {
        const Move move = pickNext(moves, scores, i);

        game.pushMove(move);
        const int score = -alphabeta(-beta, -alpha, depth - 1, game, 1);
        game.popMove();

        // An interrupted move's score is garbage. Moves finished before the stop are still valid:
        // the first one is the previous best, so the result is never worse than the last iteration.
        if (g_searchStopped) break;

        if (score > bestScore) {
            bestScore = score;
            bestMove = move;
            if (score > alpha) alpha = score;
        }
    }

    if (!g_searchStopped && bestMove != MOVE_NONE) {
        g_transpositionTable.store(hash, scoreToTT(bestScore, 0), depth, TT_EXACT, bestMove);
    }
    if (scoreOut && bestMove != MOVE_NONE) *scoreOut = bestScore;
    return bestMove;
}

int quiescenceSearch(int alpha, int beta, Game& game, int ply) {
    if (countNodeAndCheckStop()) return 0;
    if (ply >= MAX_PLY) return evalForSide(game);

    const bool inCheck = game.isInCheck();
    int bestScore;
    MovesStruct moves;

    if (inCheck) {
        // no stand-pat in check: every evasion must be considered, and no evasion means mate
        moves = game.generateAllLegalMoves();
        if (moves.count == 0) return -MATE_VALUE + ply;
        bestScore = -INF;
    } else {
        const int standPat = evalForSide(game);
        if (standPat >= beta) return standPat;
        if (standPat + DELTA_MARGIN < alpha) return standPat;
        if (standPat > alpha) alpha = standPat;
        bestScore = standPat;
        moves = game.generateAllLegalMoves(true); // captures only
    }

    int scores[MAX_MOVES];
    scoreMoves(game, moves, scores, MOVE_NONE, MAX_PLY); // no TT move or killers in quiescence

    for (int i = 0; i < moves.count; ++i) {
        const Move move = pickNext(moves, scores, i);

        game.pushMove(move);
        const int score = -quiescenceSearch(-beta, -alpha, game, ply + 1);
        game.popMove();

        if (g_searchStopped) return 0;

        if (score > bestScore) {
            bestScore = score;
            if (score > alpha) {
                alpha = score;
                if (alpha >= beta) break;
            }
        }
    }

    return bestScore;
}
