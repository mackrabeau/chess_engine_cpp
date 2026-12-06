#include "transposition.h"
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <new>

// global instance
TranspositionTable g_transpositionTable;

TranspositionTable::TranspositionTable(size_t sizeInMB)
    : storage(nullptr), entries(nullptr), size(0), bucketMask(0), generation(0) {
    resize(sizeInMB);
}

TranspositionTable::~TranspositionTable() {
    std::free(storage);
}

void TranspositionTable::resize(size_t sizeInMB) {
    std::free(storage);
    storage = nullptr;
    entries = nullptr;

    size_t bytesAvailable = sizeInMB * 1024 * 1024;
    size_t bucketsRequested = bytesAvailable / (sizeof(TTEntry) * BUCKET_SIZE);
    if (bucketsRequested == 0) bucketsRequested = 1;

    size_t buckets = 1;
    while (buckets * 2 <= bucketsRequested) buckets *= 2;
    bucketMask = buckets - 1;
    size = buckets * BUCKET_SIZE;

    // Align to 64 bytes so each bucket sits in one cache line.
    storage = std::malloc(size * sizeof(TTEntry) + 63);
    if (!storage) throw std::bad_alloc();
    uintptr_t aligned = (reinterpret_cast<uintptr_t>(storage) + 63) & ~uintptr_t(63);
    entries = reinterpret_cast<TTEntry*>(aligned);
    clear();

    std::cerr << "TT initialized: " << (size * sizeof(TTEntry)) / (1024 * 1024) << "MB (" << size
              << " entries)" << std::endl;
}

void TranspositionTable::clear() {
    if (entries) std::memset(static_cast<void*>(entries), 0, size * sizeof(TTEntry));
    generation = 0;
}

void TranspositionTable::store(U64 key, int score, int depth, TTFlag flag, Move bestMove) {
    if (depth < 0) depth = 0;
    if (depth > 255) depth = 255;

    TTEntry* b = bucket(key);
    TTEntry* target = nullptr;

    // Same position already stored: overwrite unless it holds a deeper result from this search.
    for (size_t i = 0; i < BUCKET_SIZE; ++i) {
        if (b[i].key == key) {
            TTEntry& e = b[i];
            if (depth >= e.depth || flag == TT_EXACT || e.age != generation) {
                target = &e;
                if (bestMove == MOVE_NONE) bestMove = e.bestMove;  // keep the old hash move
                break;
            }
            e.age = generation;  // still useful: protect it from eviction
            return;
        }
    }

    // Otherwise take an empty slot, or evict the entry with the lowest depth, counting each
    // search it is out of date as 8 plies less.
    if (!target) {
        int worst = 1 << 30;
        for (size_t i = 0; i < BUCKET_SIZE; ++i) {
            if (b[i].key == 0) { target = &b[i]; break; }
            int ageDiff = (generation - b[i].age) & 63;
            int value = b[i].depth - 8 * ageDiff;
            if (value < worst) { worst = value; target = &b[i]; }
        }
    }

    target->key = key;
    target->bestMove = bestMove;
    target->score = static_cast<I16>(score);
    target->depth = static_cast<U8>(depth);
    target->flag = flag;
    target->age = generation;
}

Move TranspositionTable::getBestMove(U64 key) {
    const TTEntry* e = probe(key);
    return e ? e->bestMove : MOVE_NONE;
}

double TranspositionTable::getUsage() const {
    if (!entries || size == 0) return 0.0;

    size_t used = 0;
    for (size_t i = 0; i < size; ++i) {
        if (entries[i].key != 0) ++used;
    }
    return (double)used / size * 100.0;
}
