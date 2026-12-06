#ifndef BITBOARD_H
#define BITBOARD_H

#include "types.h"

#include <array>
#include <cstddef>
#include <vector>

class MagicBitboard {
public:
    // Plain static member (not a function-local static), so hot lookups have no init guard.
    static MagicBitboard& instance() { return s_instance; }

    void init();

    // Inline: called for every slider lookup in movegen and attack detection.
    U64 rookAttacks(int square, U64 occupancy) const {
        size_t index = magicTransform(occupancy & rookMasks[square], rookMagics[square], rookRelevantBits[square]);
        return rookAttackTable[square][index];
    }
    U64 bishopAttacks(int square, U64 occupancy) const {
        size_t index = magicTransform(occupancy & bishopMasks[square], bishopMagics[square], bishopRelevantBits[square]);
        return bishopAttackTable[square][index];
    }

    // 32-bit magic multiply (the magics in bitboard.cpp are built for this form).
    static size_t magicTransform(U64 blockers, U64 magic, int bits) {
        uint32_t lower = static_cast<uint32_t>(blockers);
        uint32_t upper = static_cast<uint32_t>(blockers >> 32);
        uint32_t magicLower = static_cast<uint32_t>(magic);
        uint32_t magicUpper = static_cast<uint32_t>(magic >> 32);
        uint32_t product = (lower * magicLower) ^ (upper * magicUpper);
        return product >> (32 - bits);
    }

private:
    static MagicBitboard s_instance;

    MagicBitboard();
    ~MagicBitboard();
    MagicBitboard(const MagicBitboard&) = delete;
    MagicBitboard& operator=(const MagicBitboard&) = delete;

    U64 rookMasks[64];
    U64 bishopMasks[64];
    U64 rookMagics[64];
    U64 bishopMagics[64];
    int rookRelevantBits[64];
    int bishopRelevantBits[64];

    std::array<std::vector<U64>, 64> rookAttackTable;
    std::array<std::vector<U64>, 64> bishopAttackTable;

    void generateMasks();
    void generateAttackTables();
    bool validateTables() const;
};


#endif // BITBOARD_H