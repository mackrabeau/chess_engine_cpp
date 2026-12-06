#include "evaluation.h"
#include <array>
#include <cmath>

namespace evaluation {

const int INIT_TOTAL = Pwt * 16 + Nwt * 4 + Bwt * 4 + Rwt * 4 + Qwt * 2;

// The PSTs in types.h are written rank 8 first (as you read a diagram), from white's point of view.
// With a1 = 0, white looks up table[sq ^ 56]; black's view is the vertical mirror, so it looks up table[sq].
static inline int pstSum(U64 whiteBB, U64 blackBB, const int* table) {
    int score = 0;
    while (whiteBB) {
        score += table[__builtin_ctzll(whiteBB) ^ 56];
        whiteBB &= whiteBB - 1;
    }
    while (blackBB) {
        score -= table[__builtin_ctzll(blackBB)];
        blackBB &= blackBB - 1;
    }
    return score;
}

int evaluateBoard(const Board& board) {
    const U64 white = board.pieceBB[nWhite];
    const U64 black = board.pieceBB[nBlack];

    int score = 0;
    score += pstSum(board.pieceBB[nPawns] & white, board.pieceBB[nPawns] & black, wpTable);
    score += pstSum(board.pieceBB[nKnights] & white, board.pieceBB[nKnights] & black, wnTable);
    score += pstSum(board.pieceBB[nBishops] & white, board.pieceBB[nBishops] & black, wbTable);
    score += pstSum(board.pieceBB[nRooks] & white, board.pieceBB[nRooks] & black, wrTable);
    score += pstSum(board.pieceBB[nQueens] & white, board.pieceBB[nQueens] & black, wqTable);
    score += pstSum(board.pieceBB[nKings] & white, board.pieceBB[nKings] & black, wkMidTable);

    return score + materialScore(board);

    // int v = score + materialScore(board);
    // return (board.gameInfo & 1) ? v : -v; // if black to move, invert scores
}

int materialScore(const Board& board) {
    
    int score = 0;

    score += __builtin_popcountll(board.getWhitePawns()) * Pwt;   // Pawns
    score += __builtin_popcountll(board.getWhiteKnights()) * Nwt; // Knights
    score += __builtin_popcountll(board.getWhiteBishops()) * Bwt; // Bishops
    score += __builtin_popcountll(board.getWhiteRooks()) * Rwt;   // Rooks
    score += __builtin_popcountll(board.getWhiteQueens()) * Qwt;  // Queens

    score -= __builtin_popcountll(board.getBlackPawns()) * Pwt;
    score -= __builtin_popcountll(board.getBlackKnights()) * Nwt;
    score -= __builtin_popcountll(board.getBlackBishops()) * Bwt;
    score -= __builtin_popcountll(board.getBlackRooks()) * Rwt;
    score -= __builtin_popcountll(board.getBlackQueens()) * Qwt;

    return score;
}


std::vector<float> piecePlanes(const Board& board) {
    std::vector<float> output;
    output.reserve(12 * 64); // 12 planes (6 pieces, 2 colours) for each of the 64 squares

    auto push_plane = [&](U64 pieceBB) {
        for (int sq = 0; sq < 64; ++sq) {
            output.push_back((pieceBB & (1ULL << sq)) ? 1.0f : 0.0f);
        }
    };

    // white planes
    push_plane(board.getWhitePawns());
    push_plane(board.getWhiteKnights());
    push_plane(board.getWhiteBishops());
    push_plane(board.getWhiteRooks());
    push_plane(board.getWhiteQueens());
    push_plane(board.getWhiteKing());

    // black planes
    push_plane(board.getBlackPawns());
    push_plane(board.getBlackKnights());
    push_plane(board.getBlackBishops());
    push_plane(board.getBlackRooks());
    push_plane(board.getBlackQueens());
    push_plane(board.getBlackKing());

    return output;
}

// heuristic to compute what phase the game is in, normalized [0.. 1]
// 1 is opening, 0 is endgame
float computePhase(const Board& board) {

    int white_sum =
        __builtin_popcountll(board.getWhitePawns()) * Pwt +
        __builtin_popcountll(board.getWhiteKnights()) * Nwt +
        __builtin_popcountll(board.getWhiteBishops()) * Bwt +
        __builtin_popcountll(board.getWhiteRooks()) * Rwt +
        __builtin_popcountll(board.getWhiteQueens()) * Qwt;

    int black_sum =
        __builtin_popcountll(board.getBlackPawns()) * Pwt +
        __builtin_popcountll(board.getBlackKnights()) * Nwt +
        __builtin_popcountll(board.getBlackBishops()) * Bwt +
        __builtin_popcountll(board.getBlackRooks()) * Rwt +
        __builtin_popcountll(board.getBlackQueens()) * Qwt;

    int total = white_sum + black_sum;
    float phase = (float)total / (float)INIT_TOTAL;
    if (phase < 0.0f) phase = 0.0f;
    if (phase > 1.0f) phase = 1.0f;
    return phase;
}




}
