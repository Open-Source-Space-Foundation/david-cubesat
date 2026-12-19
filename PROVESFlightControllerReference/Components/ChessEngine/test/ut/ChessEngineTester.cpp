// ======================================================================
// \title  ChessEngineTester.cpp
// \brief  Test harness for the ChessEngine component
// ======================================================================

#include "ChessEngineTester.hpp"

#include <string>

namespace Components {

namespace {
//! Rate-group ticks a reply may take before the test fails
constexpr U32 MAX_TICKS = 2000;
}  // namespace

ChessEngineTester::ChessEngineTester()
    : ChessEngineGTestBase("ChessEngineTester", ChessEngineTester::MAX_HISTORY_SIZE), component("ChessEngine") {
    this->initComponents();
    this->connectPorts();
}

ChessEngineTester::~ChessEngineTester() {
    this->component.deinit();
}

std::string ChessEngineTester::lastBoard() const {
    return this->eventHistory_Board->at(this->eventHistory_Board->size() - 1).placement.toChar();
}

U32 ChessEngineTester::tickUntilEngineMoves() {
    const FwSizeType before = this->eventHistory_EngineMoved->size();
    for (U32 tick = 1; tick <= MAX_TICKS; ++tick) {
        this->invoke_to_run(0, 0);
        if (this->eventHistory_EngineMoved->size() > before || this->eventHistory_GameOver->size() > 0) {
            return tick;
        }
    }
    ADD_FAILURE() << "engine did not move within " << MAX_TICKS << " ticks";
    return MAX_TICKS;
}

void ChessEngineTester::testRejectsBadInput() {
    this->sendCmd_MOVE(0, 1, Fw::CmdStringArg("e2e4"));
    ASSERT_CMD_RESPONSE(0, ChessEngine::OPCODE_MOVE, 1, Fw::CmdResponse::VALIDATION_ERROR);
    ASSERT_EVENTS_NoGame_SIZE(1);

    this->sendCmd_NEW_GAME(0, 2, ChessSide::BLACK, 0);
    ASSERT_CMD_RESPONSE(1, ChessEngine::OPCODE_NEW_GAME, 2, Fw::CmdResponse::VALIDATION_ERROR);
    this->sendCmd_NEW_GAME(0, 3, ChessSide::BLACK, ChessEngine::MAX_DEPTH + 1);
    ASSERT_CMD_RESPONSE(2, ChessEngine::OPCODE_NEW_GAME, 3, Fw::CmdResponse::VALIDATION_ERROR);
    ASSERT_EVENTS_BadDepth_SIZE(2);
    ASSERT_EVENTS_BadDepth(1, ChessEngine::MAX_DEPTH + 1);
    ASSERT_EVENTS_GameStarted_SIZE(0);
}

void ChessEngineTester::testMoveAndReply() {
    this->sendCmd_NEW_GAME(0, 1, ChessSide::BLACK, 3);
    ASSERT_CMD_RESPONSE(0, ChessEngine::OPCODE_NEW_GAME, 1, Fw::CmdResponse::OK);
    ASSERT_EVENTS_GameStarted(0, ChessSide::BLACK, 3);
    ASSERT_EVENTS_Board(0, "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w");

    // The engine only thinks on rate-group ticks, so no reply comes with the command.
    this->sendCmd_MOVE(0, 2, Fw::CmdStringArg("e2e4"));
    ASSERT_CMD_RESPONSE(1, ChessEngine::OPCODE_MOVE, 2, Fw::CmdResponse::OK);
    ASSERT_EVENTS_EngineMoved_SIZE(0);

    this->sendCmd_MOVE(0, 3, Fw::CmdStringArg("d2d4"));
    ASSERT_CMD_RESPONSE(2, ChessEngine::OPCODE_MOVE, 3, Fw::CmdResponse::BUSY);
    ASSERT_EVENTS_EngineThinking_SIZE(1);

    this->tickUntilEngineMoves();
    ASSERT_EVENTS_EngineMoved_SIZE(1);
    const EventEntry_EngineMoved& reply = this->eventHistory_EngineMoved->at(0);
    ASSERT_EQ(reply.depth, 3);
    ASSERT_GT(reply.nodes, 0U);
    ASSERT_LE(reply.nodes, ChessEngine::NODE_BUDGET + Chess::Search::MAX_PLY);

    // The engine's reply is on the board, after 1. e4, with white to move.
    Chess::Position expected;
    expected.reset();
    Chess::MoveList scratch;
    Chess::Move m = Chess::NO_MOVE;
    Chess::Undo undo;
    ASSERT_TRUE(expected.parseLegal("e2e4", m, scratch));
    expected.makeLegal(m, undo);
    ASSERT_TRUE(expected.parseLegal(reply.move.toChar(), m, scratch)) << reply.move.toChar();
    expected.makeLegal(m, undo);
    char placement[Chess::PLACEMENT_LENGTH];
    expected.placement(placement);
    ASSERT_EQ(this->lastBoard(), std::string(placement));

    this->sendCmd_MOVE(0, 4, Fw::CmdStringArg("e4e6"));
    ASSERT_CMD_RESPONSE(3, ChessEngine::OPCODE_MOVE, 4, Fw::CmdResponse::VALIDATION_ERROR);
    ASSERT_EVENTS_IllegalMove(0, "e4e6");

    this->sendCmd_SHOW_BOARD(0, 5);
    ASSERT_CMD_RESPONSE(4, ChessEngine::OPCODE_SHOW_BOARD, 5, Fw::CmdResponse::OK);
    ASSERT_EQ(this->lastBoard(), std::string(placement));
}

void ChessEngineTester::testEngineOpensAsWhite() {
    this->sendCmd_NEW_GAME(0, 1, ChessSide::WHITE, 2);
    ASSERT_CMD_RESPONSE(0, ChessEngine::OPCODE_NEW_GAME, 1, Fw::CmdResponse::OK);
    this->tickUntilEngineMoves();
    ASSERT_EVENTS_EngineMoved_SIZE(1);
    ASSERT_EQ(this->lastBoard().back(), 'b');
}

void ChessEngineTester::testPlaysAGameToTheEnd() {
    this->sendCmd_NEW_GAME(0, 1, ChessSide::BLACK, 2);
    Chess::Position mirror;
    mirror.reset();
    Chess::MoveList scratch;
    U32 rng = 7;
    U32 seq = 2;
    for (U32 turn = 0; turn < 300 && this->eventHistory_GameOver->size() == 0; ++turn) {
        // Ground plays a random legal move.
        Chess::Move legal[Chess::MAX_MOVES];
        U16 count = 0;
        const U16 n = mirror.generate(scratch, Chess::MAX_MOVES, false);
        for (U16 i = 0; i < n; ++i) {
            Chess::Undo u;
            if (mirror.makeLegal(scratch[i], u)) {
                mirror.unmake(scratch[i], u);
                legal[count++] = scratch[i];
            }
        }
        ASSERT_GT(count, 0);
        rng = rng * 1103515245U + 12345U;
        const Chess::Move ours = legal[(rng >> 16) % count];
        char uci[Chess::UCI_LENGTH];
        Chess::moveToUci(ours, uci);
        this->clearHistory();
        this->sendCmd_MOVE(0, seq, Fw::CmdStringArg(uci));
        ASSERT_CMD_RESPONSE(0, ChessEngine::OPCODE_MOVE, seq, Fw::CmdResponse::OK);
        ++seq;
        Chess::Undo u;
        mirror.makeLegal(ours, u);
        if (this->eventHistory_GameOver->size() > 0) {
            break;
        }
        this->tickUntilEngineMoves();
        ASSERT_EVENTS_EngineMoved_SIZE(1);
        Chess::Move theirs = Chess::NO_MOVE;
        ASSERT_TRUE(mirror.parseLegal(this->eventHistory_EngineMoved->at(0).move.toChar(), theirs, scratch));
        mirror.makeLegal(theirs, u);
        char placement[Chess::PLACEMENT_LENGTH];
        mirror.placement(placement);
        ASSERT_EQ(this->lastBoard(), std::string(placement));
    }
    ASSERT_EVENTS_GameOver_SIZE(1);
    ASSERT_EVENTS_GameOver(0, ChessResult::BLACK_WINS);

    this->sendCmd_MOVE(0, seq, Fw::CmdStringArg("a2a3"));
    ASSERT_CMD_RESPONSE(1, ChessEngine::OPCODE_MOVE, seq, Fw::CmdResponse::VALIDATION_ERROR);
    ASSERT_EVENTS_NoGame_SIZE(1);
}

}  // namespace Components
