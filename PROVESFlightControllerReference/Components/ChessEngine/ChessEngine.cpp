// ======================================================================
// \title  ChessEngine.cpp
// \brief  F Prime wrapper that plays the Chess core against ground commands
// ======================================================================

#include "PROVESFlightControllerReference/Components/ChessEngine/ChessEngine.hpp"

#include "Fw/Types/String.hpp"
#include "Os/RawTime.hpp"

namespace Components {

ChessEngine::ChessEngine(const char* const compName) : ChessEngineComponentBase(compName) {
    m_position.reset();
}

void ChessEngine::run_handler(FwIndexType portNum, U32 context) {
    if (!m_search.running()) {
        return;
    }
    Os::RawTime start;
    static_cast<void>(start.now());
    for (U32 i = 0; i < MAX_CHECKS; ++i) {
        if (m_search.step(STEPS_PER_CHECK)) {
            playEngineMove();
            return;
        }
        Os::RawTime now;
        U32 elapsed = 0;
        if (now.now() != Os::RawTime::OP_OK || now.getDiffUsec(start, elapsed) != Os::RawTime::OP_OK ||
            elapsed >= SLICE_USEC) {
            return;
        }
    }
}

void ChessEngine::NEW_GAME_cmdHandler(FwOpcodeType opCode,
                                      U32 cmdSeq,
                                      const Components::ChessSide& engineSide,
                                      U8 depth) {
    if (depth < 1 || depth > MAX_DEPTH) {
        this->log_WARNING_LO_BadDepth(depth);
        this->cmdResponse_out(opCode, cmdSeq, Fw::CmdResponse::VALIDATION_ERROR);
        return;
    }
    m_position.reset();
    m_depth = depth;
    m_playing = true;
    m_search = Chess::Search();
    this->log_ACTIVITY_HI_GameStarted(engineSide, depth);
    reportBoard();
    if (engineSide == Components::ChessSide::WHITE) {
        startThinking();
    }
    this->cmdResponse_out(opCode, cmdSeq, Fw::CmdResponse::OK);
}

void ChessEngine::MOVE_cmdHandler(FwOpcodeType opCode, U32 cmdSeq, const Fw::CmdStringArg& move) {
    if (!m_playing) {
        this->log_WARNING_LO_NoGame();
        this->cmdResponse_out(opCode, cmdSeq, Fw::CmdResponse::VALIDATION_ERROR);
        return;
    }
    if (m_search.running()) {
        this->log_WARNING_LO_EngineThinking();
        this->cmdResponse_out(opCode, cmdSeq, Fw::CmdResponse::BUSY);
        return;
    }
    Chess::Move parsed = Chess::NO_MOVE;
    Chess::Undo undo;
    if (!m_position.parseLegal(move.toChar(), parsed, m_scratch) || !m_position.makeLegal(parsed, undo)) {
        this->log_WARNING_LO_IllegalMove(move);
        this->cmdResponse_out(opCode, cmdSeq, Fw::CmdResponse::VALIDATION_ERROR);
        return;
    }
    if (!endIfOver()) {
        startThinking();
    }
    this->cmdResponse_out(opCode, cmdSeq, Fw::CmdResponse::OK);
}

void ChessEngine::SHOW_BOARD_cmdHandler(FwOpcodeType opCode, U32 cmdSeq) {
    reportBoard();
    this->cmdResponse_out(opCode, cmdSeq, Fw::CmdResponse::OK);
}

void ChessEngine::startThinking() {
    m_search.start(m_position, m_depth, NODE_BUDGET);
}

void ChessEngine::playEngineMove() {
    const Chess::Move move = m_search.best();
    Chess::Undo undo;
    // A finished search on an ongoing game always holds a legal move; anything else ends the game as a draw
    // rather than asserting on a flight vehicle.
    if (move == Chess::NO_MOVE || !m_position.makeLegal(move, undo)) {
        m_playing = false;
        this->log_ACTIVITY_HI_GameOver(Components::ChessResult::DRAW);
        return;
    }
    char uci[Chess::UCI_LENGTH];
    Chess::moveToUci(move, uci);
    this->log_ACTIVITY_HI_EngineMoved(Fw::String(uci), m_search.score(), m_search.depth(), m_search.nodes());
    reportBoard();
    static_cast<void>(endIfOver());
}

void ChessEngine::reportBoard() {
    char placement[Chess::PLACEMENT_LENGTH];
    m_position.placement(placement);
    this->log_ACTIVITY_HI_Board(Fw::String(placement));
}

bool ChessEngine::endIfOver() {
    switch (m_position.outcome(m_scratch)) {
        case Chess::Outcome::ONGOING:
            return false;
        case Chess::Outcome::WHITE_WINS:
            this->log_ACTIVITY_HI_GameOver(Components::ChessResult::WHITE_WINS);
            break;
        case Chess::Outcome::BLACK_WINS:
            this->log_ACTIVITY_HI_GameOver(Components::ChessResult::BLACK_WINS);
            break;
        default:
            this->log_ACTIVITY_HI_GameOver(Components::ChessResult::DRAW);
            break;
    }
    m_playing = false;
    return true;
}

}  // namespace Components
