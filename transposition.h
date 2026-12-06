#ifndef TRANSPOSITION_H
#define TRANSPOSITION_H

#include "types.h"
#include "move.h"

typedef uint64_t U64;
typedef int16_t I16;
typedef uint8_t U8;

enum TTFlag {
    TT_EXACT = 0,
    TT_LOWER = 1,
    TT_UPPER = 2
};

struct TTEntry {
    U64 key;        // Zobrist hash key; 0 = empty slot
    Move bestMove;
    I16 score;      // node-relative for mate scores (see scoreToTT)
    U8 depth;
    U8 flag : 2;    // TTFlag
    U8 age : 6;     // TranspositionTable generation when stored (wraps at 64)
};
static_assert(sizeof(TTEntry) == 16, "TTEntry should stay 16 bytes (4 per cache line)");

class TranspositionTable {
private:
    static const size_t DEFAULT_SIZE_MB = 64;
    static const size_t BUCKET_SIZE = 4;  // entries per bucket = one 64-byte cache line
    void* storage;       // raw allocation, over-allocated for 64-byte alignment
    TTEntry* entries;    // aligned, size entries
    size_t size;         // total entries (multiple of BUCKET_SIZE)
    size_t bucketMask;   // number of buckets - 1
    U8 generation;

    TTEntry* bucket(U64 key) const { return entries + (key & bucketMask) * BUCKET_SIZE; }

public:
    TranspositionTable(size_t sizeInMB = DEFAULT_SIZE_MB);
    ~TranspositionTable();

    void clear();
    void resize(size_t sizeInMB);
    // Call once per root search (each UCI `go`): entries from older searches become preferred victims.
    void newSearch() { generation = (generation + 1) & 63; }

    // Returns the entry stored for `key`, or nullptr. The caller checks depth and bound, after
    // converting the score with scoreFromTT() (mate scores are stored node-relative).
    const TTEntry* probe(U64 key) const {
        const TTEntry* b = bucket(key);
        for (size_t i = 0; i < BUCKET_SIZE; ++i) {
            if (b[i].key == key) return &b[i];
        }
        return nullptr;
    }
    void store(U64 key, int score, int depth, TTFlag flag, Move bestMove);
    
    // Statistics
    size_t getSize() const { return size; }
    double getUsage() const;

    Move getBestMove(U64 key);

    
    // Disable copy constructor and assignment
    TranspositionTable(const TranspositionTable&) = delete;
    TranspositionTable& operator=(const TranspositionTable&) = delete;

};

// ✅ Global TT instance
extern TranspositionTable g_transpositionTable;






#endif // TRANSPOSITION_H