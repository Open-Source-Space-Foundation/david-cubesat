// ======================================================================
// \title  ChessEngineTester.hpp
// \brief  Test harness for the ChessEngine component
// ======================================================================

#ifndef Components_ChessEngineTester_HPP
#define Components_ChessEngineTester_HPP

#include <string>

#include "PROVESFlightControllerReference/Components/ChessEngine/ChessEngine.hpp"
#include "PROVESFlightControllerReference/Components/ChessEngine/ChessEngineGTestBase.hpp"

namespace Components {

class ChessEngineTester final : public ChessEngineGTestBase {
  public:
    static const FwSizeType MAX_HISTORY_SIZE = 64;
    static const FwEnumStoreType TEST_INSTANCE_ID = 0;

    ChessEngineTester();
    ~ChessEngineTester();

    //! Out-of-range depth and moves without a game are rejected
    void testRejectsBadInput();
    //! A legal move is answered by EngineMoved and Board after rate-group ticks; illegal and early moves are refused
    void testMoveAndReply();
    //! The engine moves first when it plays white
    void testEngineOpensAsWhite();
    //! A whole game against a random mover ends in GameOver, after which MOVE needs a new game
    void testPlaysAGameToTheEnd();

  private:
    void connectPorts();
    void initComponents();
    //! Ticks the rate group until the engine has answered; returns the tick count
    U32 tickUntilEngineMoves();
    //! The placement in the last Board event
    std::string lastBoard() const;

    ChessEngine component;
};

}  // namespace Components

#endif
