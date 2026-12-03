#ifndef BITACCU_H
#define BITACCU_H

#include <cstdint>
#include <cstring>


namespace BITACCU {

    struct BitAccu {
        uint64_t addsWhites[12] = {0};
        uint64_t addsBlacks[12] = {0};
        uint64_t removesWhites[12] = {0};
        uint64_t removesBlacks[12] = {0};
    };

    inline void RefreshWhite(BitAccu &bitAcc) {
        std::memset(bitAcc.addsWhites, 0, sizeof(bitAcc.addsWhites));
        std::memset(bitAcc.removesWhites, 0, sizeof(bitAcc.removesWhites));
    }

    inline void RefreshBlack(BitAccu &bitAcc) {
        std::memset(bitAcc.addsBlacks, 0, sizeof(bitAcc.addsBlacks));
        std::memset(bitAcc.removesBlacks, 0, sizeof(bitAcc.removesBlacks));
    }

    inline void Refresh(BitAccu &bitAcc) {
        RefreshWhite(bitAcc);
        RefreshBlack(bitAcc);
    }

    inline void AddWhite(int piece, int loc, int mirrorWhite, BitAccu &bitAcc) {
        bitAcc.addsWhites[piece] |= (1ULL << (loc ^ mirrorWhite));
        uint64_t maskWhite = bitAcc.addsWhites[piece] & bitAcc.removesWhites[piece];
        bitAcc.addsWhites[piece] ^= maskWhite;
        bitAcc.removesWhites[piece] ^= maskWhite;
    }

    inline void AddBlack(int piece, int loc, int mirrorBlack, BitAccu &bitAcc) {
        int blackPiece = piece + ((piece & 1) * -2) + 1;
        bitAcc.addsBlacks[blackPiece] |= (1ULL << (loc ^ 56 ^ mirrorBlack));
        uint64_t maskBlack = bitAcc.addsBlacks[blackPiece] & bitAcc.removesBlacks[blackPiece];
        bitAcc.addsBlacks[blackPiece] ^= maskBlack;
        bitAcc.removesBlacks[blackPiece] ^= maskBlack;
    }

    inline void Add(int piece, int loc, int mirrorWhite, int mirrorBlack, BitAccu &bitAcc) {
        AddWhite(piece, loc, mirrorWhite, bitAcc);
        AddBlack(piece, loc, mirrorBlack, bitAcc);
    }

    inline void RemoveWhite(int piece, int loc, int mirrorWhite, BitAccu &bitAcc) {
        bitAcc.removesWhites[piece] |= (1ULL << (loc ^ mirrorWhite));
        uint64_t maskWhite = bitAcc.addsWhites[piece] & bitAcc.removesWhites[piece];
        bitAcc.addsWhites[piece] ^= maskWhite;
        bitAcc.removesWhites[piece] ^= maskWhite;
    }

    inline void RemoveBlack(int piece, int loc, int mirrorBlack, BitAccu &bitAcc) {
        int blackPiece = piece + ((piece & 1) * -2) + 1;
        bitAcc.removesBlacks[blackPiece] |= (1ULL << (loc ^ 56 ^ mirrorBlack));
        uint64_t maskBlack = bitAcc.addsBlacks[blackPiece] & bitAcc.removesBlacks[blackPiece];
        bitAcc.addsBlacks[blackPiece] ^= maskBlack;
        bitAcc.removesBlacks[blackPiece] ^= maskBlack;
    }

    inline void Remove(int piece, int loc, int mirrorWhite, int mirrorBlack, BitAccu &bitAcc) {
        RemoveWhite(piece, loc, mirrorWhite, bitAcc);
        RemoveBlack(piece, loc, mirrorBlack, bitAcc);
    }

}




#endif