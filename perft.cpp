#include "board.h"
#include "game.h"
#include "move.h"

#include <iostream>
#include <cassert>
#include <chrono>
#include <iomanip>
#include <string>

using namespace std;
using namespace std::chrono;

long long perft(Game& game, int depth) {
    if (depth == 0) return 1;

    MovesStruct moves = game.generateAllLegalMoves();

    if (depth == 1) {
        return moves.getNumMoves();
    }

    long long nodes = 0;

    for (int i = 0; i < moves.getNumMoves(); ++i) {
        Move move = moves.getMove(i);
        game.pushMove(move);
        nodes += perft(game, depth - 1);
        game.popMove();
    }
    return nodes;
}

void perftN(Game& game, int depth) {
    game.enableFastMode();
    // Game game(fen);
    MovesStruct legalMoves = game.generateAllLegalMoves();

    auto totalStart = high_resolution_clock::now();
    long long totalNodes = 0;
    
    cout << "\ngo perft " << depth << endl;
    cout << "=====================================" << endl;
    for (int i = 0; i < legalMoves.getNumMoves(); ++i) {
        Move move = legalMoves.getMove(i);

        game.pushMove(move);
        string moveStr = moveToString(move);
        long long nodes = perft(game, depth - 1);
        game.popMove();

        cout << moveStr << ": " << nodes << endl;

        totalNodes += nodes;
    }
    
    game.disableFastMode();

    auto totalEnd = high_resolution_clock::now();
    auto totalDuration = duration_cast<milliseconds>(totalEnd - totalStart);

    cout << "=====================================" << endl;
    cout << "Total nodes: " << totalNodes << endl;
    cout << "Total time: " << totalDuration.count() << "ms" << endl;
    cout << "Nodes per second: " << fixed << setprecision(0) << (totalNodes * 1000.0) / totalDuration.count() << endl;
    cout << "Average time per move: " << fixed << setprecision(2) << (double)totalDuration.count() / legalMoves.getNumMoves() << "ms" << endl;

}

bool verifyStandard(bool verbose = true) {
    struct Test { string fen; int depth; long long expected; };
    vector<Test> tests = {
        {"rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 5, 4865609},
        {"r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", 4, 4085603},
        // chessprogramming.org perft positions 3-5 (3 covers en passant exposing the king on its rank)
        {"8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 6, 11030083},
        {"r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1", 5, 15833292},
        {"rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", 4, 2103487},
    };

    bool allPassed = true;
    
    for (auto& test : tests) {
        Game game(test.fen);
        long long result = perft(game, test.depth);
        double ratio = (double)result / test.expected;
        bool pass = (result == test.expected);
        allPassed = allPassed && pass;

        if (verbose) {
            cout << (pass ? "[PASS] " : "[FAIL] ")
                 << "Expected: " << test.expected << ", Got: " << result
                 << " (ratio: " << fixed << setprecision(3) << ratio << ")" << endl;
        }
    }

    return allPassed;
}


int main(int argc, char* argv[]) {
    bool benchmarkMode = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--bench") {
            benchmarkMode = true;
        }
    }

    bool ok = verifyStandard(true);
    if (!ok) {
        cerr << "Perft verification failed." << endl;
        return 1;
    }

    if (!benchmarkMode) {
        return 0;
    }

    Game game("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1");
    // Game game("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1");
    
    perftN(game, 4);

    // U64 bitboard = game.getPinnedPieces(game.board.friendlyColour());
    // U64 mask = game.getPinnedMask(__builtin_ctzll(bitboard), game.board.friendlyColour());
    
    // std::cout << "\n";    
    // for (int r = 7; r >= 0; r --){
    //     for (int c = 0; c < 8; c ++){

    //         int sq = r * 8 + c;

    //         char piece;

    //         if (bitboard >> sq & 1ULL){
    //             piece = 'x';
    //         } else {
    //             piece = '.';
    //         }
    //         std::cout<< piece << " ";
    //     }
    //     std::cout<< "\n";
    // }

    // std::cout << "\n";    
    // for (int r = 7; r >= 0; r --){
    //     for (int c = 0; c < 8; c ++){

    //         int sq = r * 8 + c;

    //         char piece;
            
    //         if (mask >> sq & 1ULL){
    //             piece = 'x';
    //         } else {
    //             piece = '.';
    //         }
    //         std::cout<< piece << " ";
    //     }
    //     std::cout<< "\n";
    // }
    return 0;
}
