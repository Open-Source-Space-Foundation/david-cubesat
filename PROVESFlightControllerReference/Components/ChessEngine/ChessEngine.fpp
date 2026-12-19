module Components {
    @ The side the engine plays
    enum ChessSide { WHITE, BLACK }

    @ How a game ended
    enum ChessResult { WHITE_WINS, BLACK_WINS, DRAW }

    @ A tiny chess engine played by ground command.
    @ The engine's search runs in time-boxed slices on a rate group, so it never blocks the command dispatcher.
    passive component ChessEngine {

        @ Rate group tick that advances the engine's search
        guarded input port run: Svc.Sched

        @ Start a new game. The engine moves first when it plays white.
        guarded command NEW_GAME(
            engineSide: ChessSide @< The side the engine plays
            depth: U8 @< Full-width search depth, 1 to 6
        )

        @ Play the ground's move in UCI notation (e2e4, e7e8q). The engine answers with EngineMoved.
        guarded command MOVE(
            $move: string size 5 @< UCI move
        )

        @ Downlink the board
        guarded command SHOW_BOARD()

        event GameStarted(engineSide: ChessSide, depth: U8) \
            severity activity high \
            format "Chess game started: engine plays {}, depth {}"

        event EngineMoved($move: string size 5, score: I16, depth: U8, nodes: U32) \
            severity activity high \
            format "Engine plays {} (score {} cp, depth {}, {} nodes)"

        event Board(placement: string size 80) \
            severity activity high \
            format "Board {}"

        event IllegalMove($move: string size 5) \
            severity warning low \
            format "Illegal move {}"

        event EngineThinking() \
            severity warning low \
            format "Engine is still thinking"

        event NoGame() \
            severity warning low \
            format "No game in progress; send NEW_GAME"

        event BadDepth(depth: U8) \
            severity warning low \
            format "Depth {} is outside 1 to 6"

        event EngineFault() \
            severity warning low \
            format "Engine found no legal move in an ongoing game; game ended"

        event GameOver(result: ChessResult) \
            severity activity high \
            format "Chess game over: {}"

        ###############################################################################
        # Standard AC Ports: Required for Channels, Events, Commands, and Parameters  #
        ###############################################################################
        @ Port for requesting the current time
        time get port timeCaller

        @ Port for sending command registrations
        command reg port cmdRegOut

        @ Port for receiving commands
        command recv port cmdIn

        @ Port for sending command responses
        command resp port cmdResponseOut

        @ Port for sending textual representation of events
        text event port logTextOut

        @ Port for sending events to downlink
        event port logOut
    }
}
