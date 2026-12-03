#ifndef ACCUMULATOR_H
#define ACCUMULATOR_H


#include "../nncpp.h"
#include "../layers/layer.h"
#include "bitaccu.h"
#include <vector>
#include <algorithm>
#include <cmath>

template <int ins, int outs>
class Accumulator {

public:
    Accumulator();
    int16_t* getOutputVectorWhite();
    int16_t* getOutputVectorBlack();
    void SetMirrorWhite(bool mirrorWhite);
    void SetMirrorBlack(bool mirrorBlack);

    // Add
    void Add(int piece, int loc);
    void AddWhite(int piece, int loc);
    void AddBlack(int piece, int loc);

    // Remove
    void Remove(int piece, int loc);
    void RemoveWhite(int piece, int loc);
    void RemoveBlack(int piece, int loc);

    // Refresh
    void Refresh();
    void RefreshWhite();
    void RefreshBlack();

    void Accumulate(const Layer::Linear<int16_t, ins, outs>& layerWhite, const Layer::Linear<int16_t, ins, outs>& layerBlack, bool training = true);
    bool updateKingBucket(int w, int bl, int kingWhiteSquare, int kingBlackSquare);
    bool updateKingBucketWhite(int w, int kingWhiteSquare);
    bool updateKingBucketBlack(int bl, int kingBlackSquare);

private:
    void UpdateNNUEFeatures(const Layer::Linear<int16_t, ins, outs>& layer, uint64_t* addFeatures, uint64_t* removeFeatures, int16_t* outputVector, bool refresh);
    static constexpr int max_registers = (outs + 15) / 16;
    alignas(32) int16_t outputVectorWhites[outs] = {0};
    alignas(32) int16_t outputVectorBlacks[outs] = {0};
    BITACCU::BitAccu bitAcc;

    bool toRefreshWhite;
    bool toRefreshBlack;
    float scale;
    int mirrorWhite = 0;
    int mirrorBlack = 0;

    uint8_t curKingWhiteSquare = -1;
    uint8_t curKingBlackSquare = -1;
    bool currMirrorWhite = false;
    bool currMirrorBlack = false;
};

template <int ins, int outs>
Accumulator<ins, outs>::Accumulator() : toRefreshWhite(true), toRefreshBlack(true) {
    BITACCU::Refresh(bitAcc);
} 

template <int ins, int outs>
inline bool Accumulator<ins, outs>::updateKingBucket(int w, int bl, int kingWhiteSquare, int kingBlackSquare) {
    bool mirrorWhite = (kingWhiteSquare & 7) < 4;
    bool mirrorBlack = (kingBlackSquare & 7) < 4;

    if (mirrorWhite) {
        kingWhiteSquare ^= 7;
    }

    if (mirrorBlack) {
        kingBlackSquare ^= 7;
    }

    if (w != curKingWhiteSquare || bl != curKingBlackSquare || mirrorWhite != currMirrorWhite || mirrorBlack != currMirrorBlack) {
        curKingWhiteSquare = w;
        curKingBlackSquare = bl;
        currMirrorWhite = mirrorWhite;
        currMirrorBlack = mirrorBlack;
        SetMirrorWhite(mirrorWhite);
        SetMirrorBlack(mirrorBlack);
        return true;
    }

    return false;
}

template <int ins, int outs>
inline bool Accumulator<ins, outs>::updateKingBucketWhite(int w, int kingWhiteSquare) {
    bool mirrorWhite = (kingWhiteSquare & 7) < 4;

    if (mirrorWhite) {
        kingWhiteSquare ^= 7;
    }

    if (w != curKingWhiteSquare || mirrorWhite != currMirrorWhite) {
        curKingWhiteSquare = w;
        currMirrorWhite = mirrorWhite;
        SetMirrorWhite(mirrorWhite);
        return true;
    }

    return false;
}

template <int ins, int outs>
inline bool Accumulator<ins, outs>::updateKingBucketBlack(int bl, int kingBlackSquare) {
    bool mirrorBlack = (kingBlackSquare & 7) < 4;

    if (mirrorBlack) {
        kingBlackSquare ^= 7;
    }

    if (bl != curKingBlackSquare || mirrorBlack != currMirrorBlack) {
        curKingBlackSquare = bl;
        currMirrorBlack = mirrorBlack;
        SetMirrorBlack(mirrorBlack);
        return true;
    }

    return false;
}

template <int ins, int outs>
inline void Accumulator<ins, outs>::SetMirrorWhite(bool mirrorWhite) {
    this->mirrorWhite = mirrorWhite ? 7 : 0;
}

template <int ins, int outs>
inline void Accumulator<ins, outs>::SetMirrorBlack(bool mirrorBlack) {
    this->mirrorBlack = mirrorBlack ? 7 : 0;
}

template <int ins, int outs>
inline int16_t* Accumulator<ins, outs>::getOutputVectorWhite() {
    return outputVectorWhites;
}

template <int ins, int outs>
inline int16_t* Accumulator<ins, outs>::getOutputVectorBlack() {
    return outputVectorBlacks;
}

template <int ins, int outs>
inline void Accumulator<ins, outs>::Refresh() {
    RefreshWhite();
    RefreshBlack();
}

template <int ins, int outs>
inline void Accumulator<ins, outs>::RefreshWhite() {
    BITACCU::RefreshWhite(bitAcc);
    toRefreshWhite = true;
}

template <int ins, int outs>
inline void Accumulator<ins, outs>::RefreshBlack() {
    BITACCU::RefreshBlack(bitAcc);
    toRefreshBlack = true;
}

template <int ins, int outs>
inline void Accumulator<ins, outs>::Add(int piece, int loc) {
    BITACCU::Add(piece, loc, mirrorWhite, mirrorBlack, bitAcc);
}

template <int ins, int outs>
inline void Accumulator<ins, outs>::AddWhite(int piece, int loc) {
    BITACCU::AddWhite(piece, loc, mirrorWhite, bitAcc);
}

template <int ins, int outs>
inline void Accumulator<ins, outs>::AddBlack(int piece, int loc) {
    BITACCU::AddBlack(piece, loc, mirrorBlack, bitAcc);
}

template <int ins, int outs>
inline void Accumulator<ins, outs>::Remove(int piece, int loc) {
    BITACCU::Remove(piece, loc, mirrorWhite, mirrorBlack, bitAcc);
}

template <int ins, int outs>
inline void Accumulator<ins, outs>::RemoveWhite(int piece, int loc) {
    BITACCU::RemoveWhite(piece, loc, mirrorWhite, bitAcc);
}

template <int ins, int outs>
inline void Accumulator<ins, outs>::RemoveBlack(int piece, int loc) {
    BITACCU::RemoveBlack(piece, loc, mirrorBlack, bitAcc);
}

template <int ins, int outs>
void Accumulator<ins, outs>::UpdateNNUEFeatures(const Layer::Linear<int16_t, ins, outs>& layer, uint64_t* addFeatures, uint64_t* removeFeatures, int16_t* outputVector, bool refresh) {
    if (refresh) {
        for (int i = 0; i < outs; i++) {
            outputVector[i] = layer.biases[i];
        }
    }

    for (int i = 0; i < 12; i++) {
        while (addFeatures[i]) {
            int bitIndex = __builtin_ctzll(addFeatures[i]);
            int loc = (i << 6) + bitIndex;
            for (int j = 0; j < outs; j++) {
                outputVector[j] += layer.weights[loc * outs + j];
            }
            addFeatures[i] &= addFeatures[i] - 1;
        }
    }

    for (int i = 0; i < 12; i++) {
        while (removeFeatures[i]) {
            int bitIndex = __builtin_ctzll(removeFeatures[i]);
            int loc = (i << 6) + bitIndex;
            for (int j = 0; j < outs; j++) {
                outputVector[j] -= layer.weights[loc * outs + j];
            }
            removeFeatures[i] &= removeFeatures[i] - 1;
        }
    }

}

template <int ins, int outs>
void Accumulator<ins, outs>::Accumulate(const Layer::Linear<int16_t, ins, outs>& layerWhite, const Layer::Linear<int16_t, ins, outs>& layerBlack, bool training) {
    // Add Features
    UpdateNNUEFeatures(layerWhite, bitAcc.addsWhites, bitAcc.removesWhites, outputVectorWhites, toRefreshWhite || training); 
    UpdateNNUEFeatures(layerBlack, bitAcc.addsBlacks, bitAcc.removesBlacks, outputVectorBlacks, toRefreshBlack || training); 

    if (!training) {
        BITACCU::Refresh(bitAcc);
    }

    if (toRefreshWhite || toRefreshBlack || training) {
        toRefreshWhite = false;
        toRefreshBlack = false;
    }
    
}



#endif