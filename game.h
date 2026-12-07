#ifndef GAME_H
#define GAME_H

#include "board.h"
#include "types.h"
#include "movetables.h"
#include "move.h"

#include <iostream>
#include <cstdint>
#include <string>
#include <vector>
#include <bitset>

typedef uint64_t U64;
typedef uint16_t U16;
typedef uint8_t U8;

using namespace std;

struct BoardState {
    U64 hash;
    U16 gameInfo;
    Move move;
    enumPiece pieceMoved = nEmpty;  // Piece that was moved (for efficient unmake) - default to nEmpty
};

struct HistoryNode {
    BoardState state;
    HistoryNode* prev;
    HistoryNode* next;

    HistoryNode(const BoardState& state) : state(state), prev(nullptr), next(nullptr) {}
};

enum GameState {
    ONGOING,
    CHECKMATE,
    STALEMATE,
    DRAW_REPETITION,
    DRAW_50_MOVE,
    DRAW_INSUFFICIENT_MATERIAL
};

class Game {

public:
    Board board;
    GameState state;
    bool inMoveGeneration = false; 
    
    Game(const std::string& initialFEN = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1") 
        : board(initialFEN),
          state(ONGOING),
          inMoveGeneration(false),
          historySize(0),
          tables(MoveTables::instance()),
          useStackHistory(false),
          searchDepth(0),
          cachedState(ONGOING),
          stateNeedsUpdate(true),
          lastStateHash(0),
          cachedDrawState(false),
          drawStateValid(false),
          lastDrawCheckHash(0),
          historyHead(nullptr),
          historyTail(nullptr)
    {}

    ~Game() { clearHistory(); }

    void reset(){
        board = Board("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"); // Reset to initial state
        clearHistory();
    }

    void setPosition(const std::string& fen) {
        board = Board(fen);
        clearHistory();
        invalidateGameState();
    }

    void pushMove(Move move);
    void popMove();

    // Null move for search: passes the turn (clears en passant, flips side, updates the hash).
    // Resets the halfmove clock so isRepetition() never matches across the null move.
    // Only call when the side to move is not in check.
    void pushNullMove();
    void popNullMove() { popMove(); } // popMove restores gameInfo + hash for a MOVE_NONE entry

    void enableFastMode();
    void disableFastMode();

    bool isThreefoldRepetition() const { return isRepetition(3); }
    // true if the current position occurred `occurrences` times (counting itself) since the last
    // irreversible move. Search uses isRepetition(2).
    bool isRepetition(int occurrences) const;
    bool isFiftyMoveRule() const;
    bool isInsufficientMaterial() const;
    GameState checkForMateOrStaleMate();

    bool hasAnyLegalMove();

    // Fills `legalMoves` (resets it first). Use this form when reusing an existing MovesStruct:
    // assigning the by-value result to one copies all 874 bytes.
    void generateAllLegalMoves(MovesStruct& legalMoves, bool isCaptureOnly = false);
    MovesStruct generateAllLegalMoves(bool isCaptureOnly = false) {
        MovesStruct legalMoves;
        generateAllLegalMoves(legalMoves, isCaptureOnly);
        return legalMoves;
    }
    // MovesStruct generatePseudoLegalMoves();

    bool isLegal(const U8 from, const U8 to);

    bool isInCheck(); // check if the current player's king is in check
    bool isInCheck(U8 colour); // check if the specified player's king is in check
    bool isSquareAttacked(int square, U8 enemyColour); // check if the specified square is attacked by the enemy pieces

    // void generateMoves(enumPiece pieceType, int square, MovesStruct& pseudoMoves, bool isCaptureOnly = false);    // generates bitmap of all legal moves for that pieces
    void generateLegalMovesForPiece(enumPiece pieceType, int square, MovesStruct& legalMoves, U64& friendlyPieces, U64& enemyAttacks, int kingSquare, bool inCheck, bool isCaptureOnly = false);    // generates bitmap of all legal moves for that pieces

    U64 attackedBB(U8 enemyColour); // checks if square is attacked by enemy pieces

    int historySize; // to keep track of the number of moves in history

    GameState getGameState();
    GameState calculateGameState();
    // GameState getGameStateForSearch();
    bool isPositionTerminal();
    // bool isPositionTerminal(enumPiece colour);

    // int getTerminalValue(int depth);
    bool isDrawByRule();
    void invalidateGameState();


private:
    const MoveTables& tables; // reference to move tables
    bool useStackHistory = false;

    // stack of board states for move history
public:
    // stack history capacity; search keeps ply below this (MAX_PLY in search.h)
    static const int MAX_GAME_HISTORY = 256;
private:
    BoardState searchHistory[MAX_GAME_HISTORY]; // history of board states for search
    int searchDepth = 0; // current size of the search history

    // linked list for move history
    // chache game sates, the check is expensive 
    GameState cachedState = ONGOING;
    bool stateNeedsUpdate = true;
    U64 lastStateHash = 0;

    bool cachedDrawState = false;
    bool drawStateValid = false;
    U64 lastDrawCheckHash = 0;

    HistoryNode* historyHead; // pointer to the head of the history linked list
    HistoryNode* historyTail; // pointer to the tail of the history linked list

    // set by getPinnedPieces() at the start of generateAllLegalMoves; pinMasks is valid only
    // for squares in currentPinnedPieces
    U64 currentPinnedPieces = 0ULL;
    U64 pinMasks[64];

    // pieces currently putting the king in check
    U64 checkers = 0ULL;

    void clearHistory();
    void pushBoardState(const BoardState& state);
    BoardState popBoardState();

    U64 getBishopAttacks(U64 occupancy, int square);
    U64 getRookAttacks(U64 occupancy, int square);
    U64 getPinnedPieces(U8 colour);
    U64 getPinnedMask(int square, U8 colour);

    void generateKingMovesForSquare(int square, MovesStruct& legalMoves, U64& friendlyPieces, U64& enemyAttacks, bool inCheck, bool isCaptureOnly = false); 
    void generatePawnMovesForSquare(int square, MovesStruct& legalMoves, int kingSquare, bool inCheck, bool isCaptureOnly = false); 
    void generateBishopMovesForSquare(int square, MovesStruct& legalMoves, U64& friendlyPieces, int kingSquare, bool inCheck, bool isCaptureOnly = false); 
    void generateKnightMovesForSquare(int square, MovesStruct& legalMoves, U64& friendlyPieces, int kingSquare, bool inCheck, bool isCaptureOnly = false);
    void generateRookMovesForSquare(int square, MovesStruct& legalMoves, U64& friendlyPieces, int kingSquare, bool inCheck, bool isCaptureOnly = false); 
    void generateQueenMovesForSquare(int square, MovesStruct& legalMoves, U64& friendlyPieces, int kingSquare, bool inCheck, bool isCaptureOnly = false);
    
    // returns bitboard of all pieces putting king in check
    U64 getCheckers(U8 colour, int kingSquare);

    // adds moves to the pseudoMoves struct, 
    void addMovesToStructInCheck(enumPiece pieceType, MovesStruct& moves, int kingSquare, int square, U64& movesBB); // filters out illegal moves
    void addMovesToStructFast(enumPiece pieceType, MovesStruct& legalMoves, int square, U64& movesBB);

    void addPawnMovesToStructFast(MovesStruct& legalMoves, int square, U64& movesBB); 

};

#endif // GAME_H