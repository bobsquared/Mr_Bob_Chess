

/** @file search.cpp
* This file contains the main search for the engine
*
* @author Vincent Yu
*/



#include "search.h"
#include <cmath>
#include <thread>
#include "board/syzygy_probe.h"


Search::Search() {
    THREAD::setNThreads(1);
    multiPv = 1;                   /**< Number of pvs to search, default is 1.*/
    stopable = false;              /**< Used to ensure that we search atleast a depth one 1.*/
    canPrintInfo = true;
    InitLateMoveArray();
}



int Search::getTotalTime() {
   return totalTime;
}



void Search::stopSearch() {
    exit_thread_flag = true;
}



void Search::setSearch() {
    exit_thread_flag = false;
}



void Search::willPrintInfo(bool b) {
    canPrintInfo = b;
}


/**
* Initialize the late move reduction array
*/
void Search::InitLateMoveArray() {
    for (int i = 1; i < 64; i++) {
        for (int j = 1; j < 64; j++) {
            lmrReduction[i][j] = (283 * log(j) * pow(i, 0.25) + 265 * log(i) * pow(j, 0.25) + 564) / 1024.0;
        }
    }
}



/**
* Deallocate memory in the search file
*/
void Search::cleanUpSearch() {
    TT::DestroyTT();
}



void Search::setMultiPVSearch(int pvs) {
    multiPv = pvs;
}



void Search::setRFPsearch(const int value) {
    rfpVal = value;
}



void Search::setRazorsearch(const int value) {
    razorVal = value;
}



void Search::setProbcutsearch(const int value) {
    probcutVal = value;
}



void Search::setFutilitysearch(const int value) {
    futilityVal = value;
}



void Search::setHistoryLMRsearch(const int value) {
    historyLmrVal = value;
}



void Search::setHistoryLMRNoisysearch(const int value) {
    historyLmrNoisyVal = value;
}



PrevMoveInfo GetPreviousMoveInfo(Board &b) {
    MOVE prevMove = b.moveHistory.count > 0? b.moveHistory.moves[b.moveHistory.count - 1].move : NO_MOVE;
    int prevMoveTo = get_move_to(prevMove);
    return PrevMoveInfo(prevMove, get_move_from(prevMove), prevMoveTo, b.state.pieceAt[prevMoveTo] / 2);
}



PrevMoveInfo GetOurPreviousMoveInfo(Board &b) {
    if (b.moveHistory.count <= 1) {
        return PrevMoveInfo(NO_MOVE, 0, 0, 0);
    }

    MOVE ourPrevMove = b.moveHistory.moves[b.moveHistory.count - 2].move;
    MOVE prevMove = b.moveHistory.moves[b.moveHistory.count - 1].move;
    int ourPrevMoveTo = get_move_to(ourPrevMove);

    if (get_move_to(prevMove) == ourPrevMoveTo) {
        return PrevMoveInfo(NO_MOVE, 0, 0, 0);
    }
    else {
        return PrevMoveInfo(ourPrevMove, get_move_from(ourPrevMove), ourPrevMoveTo, b.state.pieceAt[ourPrevMoveTo] / 2);
    }
}


/**
* The function that searches only noisy moves
*
* Qsearch is used to improve the playing strength by evaluating only quiet positions.
* Therefore we search all noisy moves (captures and promotions and checks) until only a
* quiet position is left.
*
* @param[in, out] b     The board representation.
* @param[in, out] th    A pointer to the thread data that called the function.
* @param[in]      depth The current depth to search the current position at.
* @param[in]      alpha AB pruning alpha value.
* @param[in]      beta  AB pruning beta value.
* @param[in]      ply   The current ply/height that the search is at.
* @return               The score of the best move in the position.
*/
int Search::qsearch(Board &b, ThreadData &td, int depth, int alpha, int beta, int ply) {

    #ifdef DEBUGHASH
    b.debugZobristHash();
    #endif

    td.nodes++; // update nodes searched

    // stop the search
    if (stopable && (exit_thread_flag || ((td.nodes & 1023) == 0 && tm.outOfTime()))) {
        exit_thread_flag  = true;
        return 0;
    }

    // determine if it is a draw
    if (BITBOARD::isDraw(b.state, b.moveHistory, ply)) {
        return 2 * (td.nodes & 1) - 1;
    }

    // Probe Transpostion Table:
    bool isPv = alpha == beta - 1? false : true;
    TTEntry hashedBoard;
    uint64_t posKey = b.state.posKey;
    bool ttRet = false;
    MOVE ttMove = NO_MOVE;
    int prevAlpha = alpha;

    bool hashed = TT::probeTTQsearch(posKey, hashedBoard, ttRet, ttMove, alpha, beta, ply);
    uint8_t TTFlag = TT::getFlagsFromTT(hashedBoard.flagsAndAge);
    bool ttHit = hashed && TTFlag != NO_BOUND;

    if (!isPv && ttRet) {
        return hashedBoard.score;
    }
    
    
    bool inCheck = BITBOARD::InCheck(b.state);
    int stand_pat = inCheck? -MATE_VALUE + ply : 0;
    int rawEval = inCheck? MATE_VALUE + 1 : (hashed? hashedBoard.staticScore : EVAL::evaluate(b));
    int staticEval = rawEval;

    if (!inCheck) {
        if (!hashed) {
            TT::saveTT(td, NULL_MOVE, 0, rawEval, -99, NO_BOUND, posKey, 0);
        }

        staticEval = EVAL::dampenEval(rawEval, b.state.halfMoves);

        if (ttHit && std::abs(hashedBoard.score) < MATE_VALUE_MAX) {
            if ((TTFlag == UPPER_BOUND && hashedBoard.score < staticEval)
             || (TTFlag == LOWER_BOUND && hashedBoard.score > staticEval)
             || (TTFlag == EXACT)) {
                staticEval = hashedBoard.score;
            }
        }
    }

    if (!inCheck) {
        stand_pat = staticEval;

        // standing pat
        if (stand_pat >= beta) {
            if (std::abs(stand_pat) < MATE_VALUE_MAX) {
                stand_pat = (stand_pat + beta) / 2;
            }
            return stand_pat;
        }

        if (alpha < stand_pat) {
            alpha = stand_pat;
        }
    }

    MOVE move;
    MOVE bestMove = NULL_MOVE;
    int numMoves = 0;

    MOVE prevMove = b.moveHistory.moves[b.moveHistory.count - 1].move;
    int prevMoveTo = get_move_to(prevMove);

    MovePickDataQS mpd = MovePickDataQS(ttMove);
    while (MOVEPICK::pick_move_qs(move, b, mpd, inCheck)) {

        if (!inCheck) {
            int see = BITBOARD::seeCapture(b.state, move);

            // Prune negative SEE
            if (see < 0) {
                continue;
            }

            if (prevMoveTo != get_move_to(move)) {
                int seeEval = see + staticEval;
                if (seeEval >= beta + 201 + std::max(-161, (-depth * depth))) {
                    return seeEval;
                }

                if (seeEval >= beta && stand_pat > prevAlpha && numMoves > 0) {
                    return seeEval;
                }

                if (!(move & PROMOTION_FLAG) && seeEval < alpha - 200) {
                    stand_pat = std::max(stand_pat, seeEval + 200);
                    continue;
                }
            }
        }
        else if (inCheck && numMoves > 0 && isQuietMove(move) && stand_pat > -MATE_VALUE_MAX) {
            continue;
        }

        // Check legality
        if (!BITBOARD::isLegal(b, move)) {
            continue;
        }

        // Search more captures
        numMoves++;
        BITBOARD::make_move(b, move);
        int score = -qsearch(b, td, depth - 1, -beta, -alpha, ply + 1);
        BITBOARD::undo_move(b, move);

        if (score > stand_pat) {
            stand_pat = score;
            if (score > alpha) {
                bestMove = move;
                alpha = score;
                if (score >= beta) {
                    if (std::abs(stand_pat) < MATE_VALUE_MAX) {
                        stand_pat = (3 * stand_pat + beta) / 4;
                    }
                    break;
                }
            }
        }

    }

    if (numMoves > 0) {
        int bound = prevAlpha >= stand_pat? UPPER_BOUND : (stand_pat >= beta? LOWER_BOUND : EXACT);
        TT::saveTT(td, bestMove, stand_pat, rawEval, depth, bound, posKey, ply);
    }

    return stand_pat;
}



/**
* The function that searches the non root nodes of the current position
*
* Uses various techniques such as null move pruning, reverse futility pruning, late move pruning, etc...
*
* @param[in, out] b           The board representation.
* @param[in, out] th          A pointer to the thread data that called the function.
* @param[in]      depth       The current depth to search the current position at.
* @param[in]      alpha       AB pruning alpha value.
* @param[in]      beta        AB pruning beta value.
* @param[in]      canNullMove True if we use can null move pruning in the current call.
* @param[in]      ply         The current ply/height that the search is at.
* @return                     The score of the best move in the position.
*/
int Search::pvSearch(Board &b, ThreadData &td, int depth, int alpha, int beta, bool canNullMove, int ply, bool cutNode) {

    #ifdef DEBUGHASH
    b.debugZobristHash();
    #endif

    td.seldepth = std::max(ply, td.seldepth); // update seldepth

    // Check if there are any potential wins that don't require help mate.
    if (beta > 0 && BITBOARD::noPotentialWin(b.state)) {
        if (alpha >= 0) {
            td.nodes++;
            return 0;
        }
    }

    // Dive into Quiesence search
    if (depth <= 0 || ply >= MAX_PLY - 1) {
        return qsearch(b, td, depth - 1, alpha, beta, ply);
    }

    td.nodes++; // Increment number of nodes

    // Stop the search
    if (stopable && (exit_thread_flag || ((td.nodes & 31) == 0 && tm.outOfTime()))) {
        exit_thread_flag  = true;
        return 0;
    }

    // Determine if the position is a textbook draw
    if (BITBOARD::isDraw(b.state, b.moveHistory, ply)) {
        return 2 * (td.nodes & 1) - 1;
    }

    // Mate distance pruning
    beta = std::min(beta,  MATE_VALUE - ply);
    alpha = std::max(alpha, -MATE_VALUE + ply);

    if (alpha >= beta) {
        return alpha;
    }

    int prevAlpha = alpha;
    bool isPv = alpha == beta - 1? false : true;
    MOVE singMove = td.searchStack[ply].singMove;
    bool hasSingMove = singMove != NO_MOVE;


    // Probe Transpostion Table:
    TTEntry hashedBoard;
    uint64_t posKey = b.state.posKey;
    bool ttRet = false;
    MOVE ttMove = NO_MOVE;
    bool hashed = TT::probeTT(posKey, hashedBoard, depth, ttRet, ttMove, alpha, beta, ply);
    ttMove = hasSingMove? NO_MOVE : ttMove;
    uint8_t TTFlag = TT::getFlagsFromTT(hashedBoard.flagsAndAge);
    bool ttHit = hashed && TTFlag != NO_BOUND;

    if (ttRet && !isPv && !hasSingMove) {
        return hashedBoard.score;
    }

    bool isCheck = BITBOARD::InCheck(b.state);
    int rawEval = isCheck? MATE_VALUE + 1 : (hashed? hashedBoard.staticScore : EVAL::evaluate(b));
    int staticEval = rawEval;

    if (!isCheck) {
        if (!hashed) {
            TT::saveTT(td, NULL_MOVE, 0, rawEval, -99, NO_BOUND, posKey, 0);
        }

        staticEval = EVAL::dampenEval(rawEval, b.state.halfMoves);

        if (ttHit && std::abs(hashedBoard.score) < MATE_VALUE_MAX) {
            if ((TTFlag == UPPER_BOUND && hashedBoard.score < staticEval)
             || (TTFlag == LOWER_BOUND && hashedBoard.score > staticEval)
             || (TTFlag == EXACT)) {
                staticEval = hashedBoard.score;
            }
        }
    }

    bool improving = !isCheck && (ply >= 2? rawEval > td.searchStack[ply - 2].eval : false);
    int extLevel = td.searchStack[ply].extLevel;
    int extLevelMax = std::min(20, extLevel);
    int hashLevel = td.searchStack[ply].hashLevel;
    int phase =  EVAL::getPhase(b);

    THREAD::removeKiller(td.historyData, ply + 1);
    td.searchStack[ply].eval = rawEval;
    td.searchStack[ply + 1].hashLevel = hashLevel + ttHit;

    // Probe Syzygy Tablebases
    int res = hasSingMove? -1 : SYZYGY_PROBE::probe_wdl(b.state, ply);

    if (res != -1) {
        td.tbHits++;

        int bound = EXACT;
        if (res > MATE_VALUE_MAX - MAX_PLY) {
            bound = LOWER_BOUND;
        }
        else if (res < -MATE_VALUE_MAX + MAX_PLY) {
            bound = UPPER_BOUND;
        }

        TT::saveTT(td, NULL_MOVE, res, rawEval, depth, bound, posKey, ply);

        if (bound == EXACT || (bound == LOWER_BOUND && res >= beta) || (bound == UPPER_BOUND && res <= alpha)) {
            return res;
        }
        
        if (isPv && bound == LOWER_BOUND)
            alpha = std::max(alpha, res);
    }
    


    if (!isPv && !isCheck && !hasSingMove) {
        // Razoring
        if (depth <= 5 && staticEval + razorVal * depth <= alpha) {
            int score = qsearch(b, td, -1, alpha, beta, ply);
            if (score <= alpha) {
                return score;
            }
        }

        // Reverse futility pruning
        int rfpMargin = rfpVal 
                        - std::max(0, extLevelMax) 
                        + hashLevel 
                        + ((256 - phase) / 16)
                        - 15 * (ttHit && (hashedBoard.flagsAndAge & 0b11) != UPPER_BOUND);

        if (depth <= 6 && staticEval - rfpMargin * (depth - improving) >= beta && std::abs(staticEval) < MATE_VALUE_MAX) {
            return staticEval;
        }

        // Null move pruning
        if (canNullMove && staticEval >= beta + 25 * (phase >= 200) + 82 - depth * 7 && depth >= 1
                        && td.nullMoveTree && BITBOARD::nullMoveable(b.state)) {
            int R = 4 + depth / 4 + std::max(0, std::min((staticEval - beta) / 196, 4));
            td.searchStack[ply + 1].extLevel = extLevel;
            BITBOARD::make_null_move(b);
            int nullRet = -pvSearch(b, td, depth - R - 1, -beta, -beta + 1, false, ply + 1, false);
            BITBOARD::undo_null_move(b);

            if (nullRet >= beta && std::abs(nullRet) < MATE_VALUE_MAX) {

                if (depth >= 14 && (!ttHit || (hashedBoard.flagsAndAge & 0b11) == UPPER_BOUND)) {
                    td.nullMoveTree = false;
                    nullRet = pvSearch(b, td, depth - R - 1, beta - 1, beta, false, ply, false);
                    td.nullMoveTree = true;
                }

                if (nullRet >= beta) {
                    return nullRet;
                }

            }
        }

        // Probcut
        int probBeta = beta + probcutVal;
        if (depth > 6 && !(ttHit && hashedBoard.depth >= depth - 3 && hashedBoard.score < probBeta) && std::abs(beta) < MATE_VALUE_MAX) {
            MOVE move;

            MovePickDataQS mpd = MovePickDataQS(ttMove);
            while (MOVEPICK::pick_move_qs(move, b, mpd, false)) {
                int see = BITBOARD::seeCapture(b.state, move);

                // Prune negative SEE
                if (see < 0) {
                    continue;
                }

                // Skip the move it is not legal
                if (!BITBOARD::isLegal(b, move)) {
                    continue;
                }

                BITBOARD::make_move(b, move);
                int score = -qsearch(b, td, -1, -probBeta, -probBeta + 1, ply + 1);

                if (score >= probBeta) {
                    score = -pvSearch(b, td, depth - 4, -probBeta, -probBeta + 1, true, ply + 1, !cutNode);
                }
                BITBOARD::undo_move(b, move);

                if (score >= probBeta) {
                    TT::saveTT(td, move, score, rawEval, depth - 3, LOWER_BOUND, posKey, ply);
                    return score;
                }
            }
        }
    }
    

    // Decrease depth for positions not in tt
    // Ed Schröder's iid alternative
    // http://talkchess.com/forum3/viewtopic.php?f=7&t=74769&sid=85d340ce4f4af0ed413fba3188189cd1
    if (depth >= 6 && (isPv || cutNode) && (!ttHit || ttMove == NO_MOVE || (ttHit && hashedBoard.depth < depth - 4))) {
        depth--;
    }


    // Search
    int ret = -INFINITY_VAL;
    MOVE bestMove = NULL_MOVE;
    MOVE bestMove2 = NULL_MOVE;
    MOVE move;
    int quietsSearched = 0;
    int noisysSearched = 0;
    int numMoves = 0;
    bool isSingular = false;
    PrevMoveInfo prev = GetPreviousMoveInfo(b);
    PrevMoveInfo ourPrev = GetOurPreviousMoveInfo(b);
    MOVE counterMove = THREAD::getCounterMove(b, prev, td.historyData);
    MOVE quiets[MAX_NUM_MOVES];
    MOVE noisys[MAX_NUM_MOVES];
    
    MovePickData mpd = MovePickData(ttMove, hashedBoard.move2, hashedBoard.move3, td.historyData.killers[ply][0], td.historyData.killers[ply][1], counterMove);
    while (MOVEPICK::pick_move(move, b, prev, ourPrev, td, mpd)) {
        bool isQuiet = isQuietMove(move);
        int moveFrom = get_move_from(move);
        int moveTo = get_move_to(move);
        int hist = THREAD::getHistory(td.historyData,b.state.toMove, isQuiet, moveFrom, moveTo);
        int cmh = isQuiet * THREAD::getCounterHistory(b, prev, td.historyData, moveFrom, moveTo);
        int fuh = isQuiet * THREAD::getFollowupHistory(b, ourPrev, td.historyData, moveFrom, moveTo);
        int seeScore = 0;

        if (singMove == move) {
            continue;
        }

        if (numMoves > 0 && ret > -MATE_VALUE_MAX) {
            if (isQuiet) {
                int fDepth = std::max(1, 1 + depth - lmrReduction[std::min(63, numMoves)][std::min(63, depth)]);

                // Futility pruning
                if (!isCheck && fDepth <= 7 && staticEval + (futilityVal - extLevelMax) * fDepth + 231 <= alpha && std::abs(alpha) < MATE_VALUE_MAX) {
                    mpd.stage = BAD_CAPTURES;
                    continue;
                }

                // Late move pruning
                if (depth <= 8 && quietsSearched > lateMoveMargin[improving][std::min(8, std::max(1, depth - (!isPv * extLevelMax / 8)))]) {
                    mpd.stage = BAD_CAPTURES;
                    continue;
                }

                // History move pruning
                if (!isPv && depth <= 5 && quietsSearched >= 3 && hist + cmh + fuh < depth * depth * (-209 - (293 * improving))) {
                    mpd.stage = BAD_CAPTURES;
                    continue;
                }

            }

            // SEE pruning
            seeScore = BITBOARD::seeCapture(b.state, move);
            if (depth <= 8 && seeScore < seePruningMargin[isQuiet][depth]) {
                continue;
            }
        }

        // Skip the move it is not legal
        if (!BITBOARD::isLegal(b, move)) {
            continue;
        }

        int score;
        int extension = 0;

        // Check extension, passed pawn extension
        if ((isCheck && (extLevel <= 5 || !isQuiet)) || (BITBOARD::getPiece(b.state, moveFrom) == 0 && BITBOARD::getRankFromSideToMove(b.state, moveTo) == 6)) {
            extension = 1;
        }

        // Singular extensions
        if (depth >= 7 && !extension && ttHit && ttMove == move && (TTFlag == LOWER_BOUND || ((TTFlag == EXACT) && extLevel <= 8)) 
            && hashedBoard.depth >= depth - 3 && std::abs(hashedBoard.score) < MATE_VALUE_MAX) {
            int singVal = hashedBoard.score - (1 + isPv) * depth;

            td.searchStack[ply].singMove = move;
            score = pvSearch(b, td, depth / 2 - 1, singVal - 1, singVal, false, ply, cutNode);

            if (score < singVal) {
                isSingular = true;
                extension = 1;

                if (!isPv) {
                    if (phase >= 255) {
                        extension = 2;
                    }

                    if (score < singVal - depth * 29 / 16 && extLevel <= 8) {
                        extension++;
                    }
                    else if (isQuiet && hashedBoard.score - rawEval > 120 + depth * 5 && extLevel <= 8) {
                        extension++;
                    }
                }
                
            }
            else if (singVal >= beta) {
                TT::saveTTSecondary(posKey, td.searchStack[ply].singMove);
                td.searchStack[ply].singMove = NO_MOVE;
                return singVal;
            }
            else if (depth >= 8 && TTFlag == LOWER_BOUND) {
                if (hashedBoard.score >= beta) {
                    extension = -1 - 2 * !isPv;
                }
                else if (cutNode) {
                    extension = -2;
                }
                else if (hashedBoard.score <= alpha) {
                    extension = -1;
                }
            }
            td.searchStack[ply].singMove = NO_MOVE;
        }

        int newDepth = depth + extension; // Extend
        td.searchStack[ply + 1].extLevel = extLevel + extension;

        BITBOARD::make_move(b, move); // Make move

        // First move search at full depth and full window
        if (numMoves == 0) {
            score = -pvSearch(b, td, newDepth - 1, -beta, -alpha, true, ply + 1, isPv ? false : !cutNode);
        }
        // Late move reductions
        else if (depth >= 3 && numMoves > isPv && (!isPv || (ttHit && TTFlag != EXACT) || isQuiet)) {
            int lmr = lmrReduction[std::min(63, numMoves)][std::min(63, depth)] * (100 + extLevel * 102 / 100) / 100; // Base reduction

            lmr -= THREAD::isKiller(td.historyData, ply, move) || (counterMove == move); // Don't reduce as much for killer and counter moves
            lmr += !isQuietMove(ttMove) && ttMove != NO_MOVE && ttMove != NULL_MOVE;
            lmr += !improving; // Reduce if evaluation is improving
            lmr -= isPv; // Don't reduce as much for PV nodes
            lmr -= (hist + (!isQuiet * historyLmrNoisyVal) + cmh + fuh) / historyLmrVal; // Increase/decrease depth based on histories
            lmr += isQuiet * (quietsSearched > (improving? 45 : 59)); //Adjust if very late move
            lmr += 2 * cutNode;

            if (ttHit && !isCheck) {
                if (TTFlag == UPPER_BOUND && hashedBoard.score >= rawEval
                    && hashedBoard.depth >= depth - 2 && std::abs(alpha) < MATE_VALUE_MAX) {
                    lmr -= (isPv * 2) + std::max(-4 + 2 * !isPv, std::min(0, (rawEval - alpha) / (46 * depth + 96 * isPv)));
                }
            }

            lmr = std::min(depth - 2, std::max(lmr, 0));
            score = -pvSearch(b, td, newDepth - 1 - lmr, -alpha - 1, -alpha, true, ply + 1, true);
            if (score > alpha) {
                if (lmr > 0) {
                    newDepth += (score > ret + 40 + 2 * newDepth);
                    newDepth -= lmr > 1 && (score < ret + 8);
                    score = -pvSearch(b, td, newDepth - 1, -alpha - 1, -alpha, true, ply + 1, !cutNode);
                }
                if (score > alpha && score < beta) {
                    score = -pvSearch(b, td, newDepth - 1, -beta, -alpha, true, ply + 1, false);
                }
            }
        }
        // Null window search
        else {
            score = -pvSearch(b, td, newDepth - 1, -alpha - 1, -alpha, true, ply + 1, !cutNode);
            if (score > alpha && score < beta) {
                score = -pvSearch(b, td, newDepth - 1, -beta, -alpha, true, ply + 1, false);
            }
        }

        BITBOARD::undo_move(b, move); // Undo move

        numMoves++;
        if (score > ret) {
            ret = score;
            if (score > alpha) {
                bestMove = move;
                alpha = score;
                if (score >= beta) {
                    if (hasSingMove) {
                        td.searchStack[ply].singMove = move;
                    }
                    break;
                }

                if (depth > 2 && depth < 14 && std::abs(score) < MATE_VALUE_MAX) {
                    depth--;
                }
            }
        }

        if (isQuiet) {
            quiets[quietsSearched] = move;
            quietsSearched++;
        }
        else {
            noisys[noisysSearched] = move;
            noisysSearched++;
        }

    }

    // Stop the search
    if (stopable && exit_thread_flag) {
        return 0;
    }

    // Check for checkmates and stalemates
    if (numMoves == 0) {
        return hasSingMove? alpha : (isCheck? -MATE_VALUE + ply : 0);
    }

    // Update Histories
    if (alpha >= beta) {
        if (isQuietMove(bestMove)) {
            THREAD::insertKiller(td.historyData,ply, bestMove);
        }
        THREAD::UpdateHistories(b, prev, ourPrev, td.historyData, quiets, noisys, quietsSearched, noisysSearched, depth + (isSingular || isPv), ttMove, bestMove);
    }

    // Update Transposition tables
    assert(alpha >= prevAlpha);
    assert (bestMove != 0);
    if (!hasSingMove) {
        int bound = prevAlpha >= ret? UPPER_BOUND : (alpha >= beta? LOWER_BOUND : EXACT);
        TT::saveTT(td, bestMove, ret, rawEval, depth, bound, posKey, ply);
        if (bestMove2 != NULL_MOVE) {
            TT::saveTTSecondary(posKey, bestMove2);
        }
    }
    
    return ret;

}



/**
* The function that searches the root nodes of the current position
*
* The pvSearch function is separated from the pvSearchRoot function as
* the two functions are handled slightly differently.
*
* @param[in, out] b        The board representation.
* @param[in, out] th       A pointer to the thread data that called the function.
* @param[in]      depth    The current depth to search the current position at.
* @param[in]      moveList A list of all pseudo legal moves in the position.
* @param[in]      alpha    AB pruning alpha value.
* @param[in]      beta     AB pruning beta value.
* @param[in]      analysis True if we are in analysis mode.
* @param[in]      id       The ID of the thread that calls it.
* @return                  The info of the best move in the position.
*/
Search::BestMoveInfo Search::pvSearchRoot(Board &b, ThreadData &td, int depth, const MoveList &moveList, int alpha, int beta, bool analysis) {

    td.nodes++;
    MOVE move;
    MOVE bestMove = NULL_MOVE;
    int numMoves = 0;
    int ret = -INFINITY_VAL;
    int ply = 0;
    int prevAlpha = alpha;
    bool inCheck = BITBOARD::InCheck(b.state);

    // Probe transposition table:
    TTEntry hashedBoard;
    uint64_t posKey = b.state.posKey;
    bool ttRet = false;
    MOVE ttMove = NO_MOVE;
    bool hashed = TT::probeTT(posKey, hashedBoard, depth, ttRet, ttMove, alpha, beta, ply);

    PrevMoveInfo prev = GetPreviousMoveInfo(b);
    PrevMoveInfo ourPrev = GetOurPreviousMoveInfo(b);

    // Initialize evaluation stack
    int staticEval = inCheck? MATE_VALUE + 1 : (hashed? hashedBoard.staticScore : EVAL::evaluate(b));
    td.searchStack[ply].eval = hashed? hashedBoard.staticScore : staticEval;
    MoveList localMoveList = moveList;

    while (localMoveList.get_next_move(move)) {

        int tempRet;

        bool isQuiet = isQuietMove(move);
        int moveFrom = get_move_from(move);
        int moveTo = get_move_to(move);
        int hist = THREAD::getHistory(td.historyData, b.state.toMove, isQuiet, moveFrom, moveTo);
        int fuh = isQuiet? THREAD::getFollowupHistory(b, ourPrev, td.historyData, moveFrom, moveTo) : 0;
        int cmh = isQuiet? THREAD::getCounterHistory(b, prev, td.historyData, moveFrom, moveTo) : 0;

        // Check for legality
        if (!BITBOARD::isLegal(b, move)) {
            continue;
        }

        // UCI information
        if (totalTime > 3000 && canPrintInfo && td.id == 0 && multiPv == 1) {
            std::cout << "info depth " << depth << " currmove " << TO_ALG[get_move_from(move)] + TO_ALG[get_move_to(move)] << " currmovenumber "<< numMoves + 1 << std::endl;
        }

        BITBOARD::make_move(b, move); // Make the move

        // First move search at full depth and full window
        if (numMoves == 0) {
            tempRet = -pvSearch(b, td, depth - 1, -beta, -alpha, true, ply + 1, false);
        }
        // Late move reductions
        else if (depth >= 3 && numMoves > 1 && ((hashed && (hashedBoard.flagsAndAge & 0b11) != EXACT) || isQuiet)) {
            int lmr = lmrReduction[std::min(63, numMoves)][std::min(63, depth)];
            lmr -= (hist + (!isQuiet * historyLmrNoisyVal) + cmh + fuh) / historyLmrVal; // Increase/decrease depth based on histories
            lmr--;

            if (hashed && (hashedBoard.flagsAndAge & 0b11) == UPPER_BOUND && hashedBoard.score >= staticEval
                && hashedBoard.depth >= depth - 2 && std::abs(alpha) < MATE_VALUE_MAX) {
                lmr -= std::max(-2, std::min(0, (staticEval - alpha) / 262));
            }

            lmr = std::min(depth - 2, std::max(lmr, 0));
            tempRet = -pvSearch(b, td, depth - 1 - lmr, -alpha - 1, -alpha, true, ply + 1, true);
            if (tempRet > alpha) {
                if (lmr > 0) {
                    tempRet = -pvSearch(b, td, depth - 1, -alpha - 1, -alpha, true, ply + 1, true);
                }
                if (tempRet > alpha && tempRet < beta) {
                    tempRet = -pvSearch(b, td, depth - 1, -beta, -alpha, true, ply + 1, false);
                }
            }
        }
        // Null window search
        else {
            tempRet = -pvSearch(b, td, depth - 1, -alpha - 1, -alpha, true, ply + 1, true);
            if (tempRet > alpha && tempRet < beta) {
                tempRet = -pvSearch(b, td, depth - 1, -beta, -alpha, true, ply + 1, false);
            }
        }

        BITBOARD::undo_move(b, move); // Undo move

        numMoves++;

        // Stop the search
        if (stopable && (exit_thread_flag || tm.outOfTime())) {
            break;
        }

        if (tempRet > ret) {
            ret = tempRet;
            if (tempRet > alpha) {
                bestMove = move;
                alpha = tempRet;
                if (tempRet >= beta) {
                    break;
                }
            }
        }

    }

    if (numMoves == 0) {
        return BestMoveInfo(NO_MOVE, -9000);
    }

    // Stop the search
    if ((td.id == 0 && depth == 2 && alpha < beta && numMoves == 1 && !analysis)) {
        exit_thread_flag = true;
    }

    // Update transposition table
    if (!exit_thread_flag && !tm.outOfTime()) {
        assert (bestMove != 0);
        int bound = prevAlpha >= ret? UPPER_BOUND : (alpha >= beta? LOWER_BOUND : EXACT);
        TT::saveTT(td, bestMove, ret, staticEval, depth, bound, posKey, ply);
    }

    return BestMoveInfo(bestMove, ret);

}



/**
* The function gets the max seldepth across all threads
*
* @return Returns the seldepth.
*/
int Search::getSeldepth() {
    int ret = 0;
    for (int id = 0; id < THREAD::getNThreads(); id++) {
        ret = std::max(ret, THREAD::threadData[id].seldepth);
    }
    return ret;
}



/**
* The function gets the total nodes searched across all threads
*
* @return Returns the total nodes searched.
*/
uint64_t Search::getTotalNodesSearched() {
    uint64_t ret = 0;
    for (int id = 0; id < THREAD::getNThreads(); id++) {
        ret += THREAD::threadData[id].nodes;
    }
    return ret;
}



/**
* The function that gets the hash usage across all threads
*
* @return Returns the hash usage in permill.
*/
uint64_t Search::getHashFullTotal() {
    uint64_t writes = 0;
    for (int id = 0; id < THREAD::getNThreads(); id++) {
        writes += THREAD::threadData[id].ttWrites;
    }
    return TT::getHashFull(writes);
}



/**
* The function that gets the hash usage across all threads
*
* @return Returns the hash usage in permill.
*/
uint64_t Search::getTBHits() {
    uint64_t tbHits = 0;
    for (int id = 0; id < THREAD::getNThreads(); id++) {
        tbHits += THREAD::threadData[id].tbHits;
    }
    return tbHits;
}



/**
* Return true if the eval is mating
*/
bool Search::isMateScore(int eval) {
    if (std::abs(eval) >= MATE_VALUE_MAX) {
        return true;
    }
    return false;
}



/**
* The score of the search, convert to mate score if a mate is found.
*/
int Search::getSearchedScore(int eval) {
    int score = eval;

    // just cause it looks prettier to me
    if (score <= 1 && score >= -1) {
        score = 0;
    }

    if (isMateScore(eval)) {
        score = (MATE_VALUE - std::abs(eval) + 1) / 2;
        if (eval < 0) {
            score = -score;
        }
    }

    return score;
}



/**
* Set the search info
*/
void Search::setSearchInfo(SearchInfo &printInfo, Board &board, int depth, int eval) {
    printInfo.nodes = getTotalNodesSearched();
    printInfo.totalTime = tm.getTimePassed();
    printInfo.nps = (uint64_t) (printInfo.nodes * 1000) / ((double) printInfo.totalTime + 1);
    printInfo.depth = depth;
    printInfo.seldepth = getSeldepth();
    printInfo.score = getSearchedScore(eval);
    printInfo.eval = eval;
    printInfo.hashUsage = getHashFullTotal();
    printInfo.pv = TT::getPv(board);
}



/**
* Print the search info (UCI)
*/
void Search::printSearchInfo(SearchInfo &printInfo, std::string &pstring, MOVE move, int bound, int pv) {

    if (move == NO_MOVE || move == NULL_MOVE) {
        std::cout << pstring << std::endl;
        pstring = "";
        return;
    }

    std::string cpScoreOrMate = " score cp ";
    if (isMateScore(printInfo.eval)) {
        cpScoreOrMate = " score mate ";
    }

    std::string printedBound = "";
    if (bound == LOWER_BOUND) {
        printedBound = " lowerbound";
    }
    else if (bound == UPPER_BOUND) {
        printedBound = " upperbound";
    }

    pstring += "info depth " + std::to_string(printInfo.depth) + " seldepth " + std::to_string(printInfo.seldepth) +
        " multipv " + std::to_string(pv) + cpScoreOrMate + std::to_string(printInfo.score) + printedBound +
        " nodes " + std::to_string(printInfo.nodes) + " nps " + std::to_string(printInfo.nps) + " hashfull " + std::to_string(printInfo.hashUsage) + 
        " tbhits " + std::to_string(getTBHits()) +
        " time " + std::to_string(printInfo.totalTime) + " pv" + printInfo.pv;

    if (pv == multiPv) {
        std::cout << pstring << std::endl;
        pstring = "";
    }
    else {
        pstring += "\n";
    }
}



/**
* The function that that prepares and calls the search
*
* This includes iterative deepening, generating root moves, and aspiration windows.
* If SMP is enabled, multiple threads will call this function where ID 0 is the main thread
* and the other IDs are helper threads.
*
* @param[in] id       The ID of the thread that calls it.
* @param[in] th       A pointer to the thread data that called the function.
* @param[in] depth    The maximum depth that can be searched.
* @param[in] analysis True if we are in analysis mode.
* @param[in] b        The board representation.
*/
Search::SearchInfo Search::search(int id, ThreadData &td, int depth, int nodes, bool analysis, Board& b) {

    MOVE tempBestMove = NO_MOVE;
    MOVE bestMove = NO_MOVE;
    MOVE prevBestMove = NO_MOVE;
    int searchedEval = 0;
    int alpha;
    int beta;
    std::string cpScore;
    SearchInfo printInfo;
    std::string pstring = "";

    PrevMoveInfo prev = GetPreviousMoveInfo(b);
    PrevMoveInfo ourPrev = GetOurPreviousMoveInfo(b);

    MoveList moveListOriginal;
    MOVE_GEN::generate_all_moves(moveListOriginal, b.state);
    MOVEPICK::scoreMoves(moveListOriginal, b, prev, ourPrev, td);

    if (id == 0) {
        tm.setTimer(moveListOriginal.count);
    }

    for (int i = 1; i <= depth; i++) {

        int delta = ASPIRATION_DELTA + std::abs(searchedEval / 929);
        int aspNum = 0;

        // Use aspiration window with depth >= 4
        alpha = i >= 4? searchedEval - delta : -INFINITY_VAL;
        beta = i >= 4? searchedEval + delta : INFINITY_VAL;

        if (id == 0 && i > 1) {
            stopable = true;
        }

        MoveList moveList = moveListOriginal;
        int d = i;
        for (int pv = 1; pv < multiPv + 1; pv++) {
            while (true) {
                d = std::min(i, std::max(d, 1));
                td.seldepth = 1;
                BestMoveInfo bm = pvSearchRoot(b, td, d, moveList, alpha, beta, analysis);
                moveList.set_score_move(bm.move, 1400000 + (i * 100) + aspNum);
                searchedEval = bm.eval;

                if (stopable && (exit_thread_flag || tm.outOfTime())) {
                    break;
                }

                if (pv == 1 && bm.move != NULL_MOVE) {
                    moveListOriginal.set_score_move(bm.move, 1400000 + (i * 100) + aspNum);
                    prevBestMove = bestMove;
                    bestMove = bm.move;
                }
                tempBestMove = bm.move;

                if (tempBestMove == NO_MOVE) {
                    break;
                }

                if (id == 0) {
                    setSearchInfo(printInfo, b, i, searchedEval);
                    totalTime = tm.getTimePassed();
                }

                int bound;

                // Fail high
                if (searchedEval >= beta) {
                    beta = searchedEval + delta;
                    bound = LOWER_BOUND;
                    d--;
                }
                // Fail low
                else if (searchedEval <= alpha) {
                    beta = (alpha + beta) / 2;
                    alpha = searchedEval - delta;
                    bound = UPPER_BOUND;
                    d = i;
                }
                // exact
                else {
                    break;
                }

                aspNum++;
                delta += 10 * delta / std::max(20, 35 - i * i) + 1;

                if (id == 0 && totalTime > 3000 && canPrintInfo && multiPv == 1) {
                    printSearchInfo(printInfo, pstring, 1, bound, pv);
                }

            }

            // Do not print the search info if the time ran out during a search
            if (stopable && (exit_thread_flag || tm.outOfTime())) {
                break;
            }

            if (id == 0 && canPrintInfo) {
                printSearchInfo(printInfo, pstring, tempBestMove, EXACT, pv);
            }

            if (tempBestMove == NO_MOVE) {
                break;
            }
            
            if (pv < multiPv && !(exit_thread_flag || tm.outOfTimeRoot())) { 
                MOVE checkmove;
                moveList.get_next_move(checkmove);
                assert (checkmove == tempBestMove);
            }

        }

        // Do not print the search info if the time ran out during a search
        if (stopable && (exit_thread_flag || (id == 0 && tm.outOfTime()))) {
            break;
        }

        if (bestMove != prevBestMove && depth > 4) {
            continue;
        }

        if (id == 0 && tm.outOfTimeRootThreshold()) {
            break;
        }
        
        // Print search info if time runs out before next iteration
        if (stopable &&  (exit_thread_flag || (id == 0 && tm.outOfTimeRoot()))) {
            break;
        }

        if (nodes > 0 && getTotalNodesSearched() >= static_cast<uint64_t>(nodes)) {
            break;
        }

    }

    td.bestMove = bestMove;

    if (id == 0) {
        exit_thread_flag = true;
    }

    return printInfo;
}



void Search::moveToStruct(SearchInfo &si, MOVE move) {
    std::string algMove = "";
    
    switch (move & MOVE_FLAGS) {
        case QUEEN_PROMOTION_FLAG:
            algMove += "q";
            break;
        case QUEEN_PROMOTION_CAPTURE_FLAG:
            algMove += "q";
            break;
        case ROOK_PROMOTION_FLAG:
            algMove += "r";
            break;
        case ROOK_PROMOTION_CAPTURE_FLAG:
            algMove += "r";
            break;
        case BISHOP_PROMOTION_FLAG:
            algMove += "b";
            break;
        case BISHOP_PROMOTION_CAPTURE_FLAG:
            algMove += "b";
            break;
        case KNIGHT_PROMOTION_FLAG:
            algMove += "n";
            break;
        case KNIGHT_PROMOTION_CAPTURE_FLAG:
            algMove += "n";
            break;
    }

    si.s1 = TO_ALG[get_move_from(move)];
    si.s2 = TO_ALG[get_move_to(move)];
    si.promo = algMove;

}


/**
* The function that main calls to get the best move
*
* @param[in, out] b         The board representation.
* @param[in]      depth     The maximum depth that can be searched.
* @param[in]      wtime     The amount of time white has.
* @param[in]      btime     The amount of time black has.
* @param[in]      winc      The increment white has.
* @param[in]      binc      The increment black has.
* @param[in]      movesToGo Moves to go until the next time control.
* @param[in]      analysis  True if we are in analysis mode.
*/
Search::SearchInfo Search::beginSearch(Board &b, int depth, int nodes, int wtime, int btime, int winc, int binc, int movesToGo, bool analysis) {
    stopable = false;
    totalTime = 0;

    tm = TimeManager(b.state.toMove, wtime, btime, winc, binc, movesToGo);
    TT::incrementTTAge();
    THREAD::ClearData();

    if (TB_LARGEST > 0) {
        int tbScore = 0, tbDtz = 0;
        MOVE tbMove = SYZYGY_PROBE::probe_dtz(b.state, tbScore, tbDtz);

        if (tbMove != NO_MOVE) {
            THREAD::threadData[0].bestMove = tbMove;
            THREAD::threadData[0].tbHits++;

            if (canPrintInfo) {
                if (tbScore > 16) {
                    std::cout << "info depth 1 score cp " << MATE_VALUE_MAX  << " pv " << moveToString(tbMove) << std::endl;
                } else if (tbScore < -16) {
                    std::cout << "info depth 1 score cp " << -MATE_VALUE_MAX  << " pv " << moveToString(tbMove) << std::endl;
                } else {
                    std::cout << "info depth 1 score cp 0 pv " << moveToString(tbMove) << std::endl;
                }

                std::cout << "bestmove " << moveToString(tbMove) << std::endl;
            }

            SearchInfo ret{};
            moveToStruct(ret, tbMove);
            return ret;
        }
    }

    std::deque<std::thread> threads;
    std::vector<Board> boards(THREAD::getNThreads() - 1);
    for (int id = 1; id < THREAD::getNThreads(); id++) {
        BITBOARD::CopyAllBoard(b, boards[id - 1]);
        threads.emplace_back(&Search::search, this, id, std::ref(THREAD::threadData[id]), depth, nodes, analysis, std::ref(boards[id - 1]));
    }

    Search::SearchInfo ret = search(0, std::ref(THREAD::threadData[0]), depth, nodes, analysis, b);

    for (auto &t : threads) {
        t.join();
    }

    MOVE bestMove = THREAD::threadData[0].bestMove;
    assert(bestMove != NULL_MOVE);
    if (canPrintInfo) {
        std::cout << "bestmove " << moveToString(bestMove) << std::endl;
    }

    moveToStruct(ret, bestMove);

    return ret;
}
