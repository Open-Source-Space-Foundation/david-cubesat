// ======================================================================
// \title  ChessEngine.hpp
// \brief  F Prime wrapper that plays the Chess core against ground commands
// ======================================================================

#ifndef Components_ChessEngine_HPP
#define Components_ChessEngine_HPP

#include "PROVESFlightControllerReference/Components/ChessEngine/Chess.hpp"
#include "PROVESFlightControllerReference/Components/ChessEngine/ChessEngineComponentAc.hpp"

namespace Components {

class ChessEngine final : public ChessEngineComponentBase {
  public:
    static constexpr U8 MAX_DEPTH = 6;
    static constexpr U32 NODE_BUDGET = 10000;   //!< search nodes per engine move
    static constexpr U32 SLICE_USEC = 5000;     //!< search time per rate-group tick, checked every STEPS_PER_CHECK
    static constexpr U32 STEPS_PER_CHECK = 16;  //!< search steps between clock reads
    static constexpr U32 MAX_CHECKS = 100;      //!< caps steps per tick if the clock stops advancing

    explicit ChessEngine(const char* const compName);

  private:
    void run_handler(FwIndexType portNum, U32 context) override;

    void NEW_GAME_cmdHandler(FwOpcodeType opCode,
                             U32 cmdSeq,
                             const Components::ChessSide& engineSide,
                             U8 depth) override;
    void MOVE_cmdHandler(FwOpcodeType opCode, U32 cmdSeq, const Fw::CmdStringArg& move) override;
    void SHOW_BOARD_cmdHandler(FwOpcodeType opCode, U32 cmdSeq) override;

    void startThinking();
    void playEngineMove();
    void reportBoard();
    //! Ends the game and reports it when the side to move has no game left
    bool endIfOver();

    Chess::Position m_position;
    Chess::Search m_search;
    Chess::MoveList m_scratch;
    U8 m_depth = 1;
    bool m_playing = false;
};

}  // namespace Components

#endif
