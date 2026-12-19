---
title: Chess Engine
category: Other
---

# Components::ChessEngine

A small chess engine that the ground plays by command during a pass. It exists to demonstrate a delta
(patch) update: it is new code that a satellite running the base image does not have, small enough that
the SPatch delta that adds it is a fraction of a full image.

## Requirements

| ID | Requirement | Verification |
| --- | --- | --- |
| CE-001 | `NEW_GAME` shall start a game from the standard position, with the engine moving first when it plays white. | UT `ChessEngine.EngineOpensAsWhite` |
| CE-002 | `MOVE` shall accept only a legal move in UCI notation for the side to move. | UT `ChessCore.ParsesUci`, `ChessEngine.MoveAndReply` |
| CE-003 | The engine shall answer every accepted move with a legal move, reported by `EngineMoved` and `Board`. | UT `ChessCore.PlaysOnlyLegalMovesAndBeatsARandomMover`, `ChessEngine.PlaysAGameToTheEnd` |
| CE-004 | Move generation shall match the reference perft counts. | UT `ChessCore/Perft.*` |
| CE-005 | The search shall run only on the rate-group tick, for about `SLICE_USEC` per tick, and slicing shall not change its result. | Inspection, UT `ChessCore.SlicingDoesNotChangeTheResult` |
| CE-006 | `MOVE` while the engine thinks shall be refused with `BUSY`. | UT `ChessEngine.MoveAndReply` |
| CE-007 | The component shall use no heap, no recursion and no thread, and every loop shall be bounded. | Inspection |

## How a game runs

1. `chessEngine.NEW_GAME WHITE|BLACK <depth>` starts a game. `GameStarted` and `Board` come down. If the
   engine plays white, it starts thinking at once.
2. The ground sends its move with `chessEngine.MOVE <uci>`, for example `e2e4`, `e1g1` (castling) or
   `e7e8q` (promotion; a missing letter means queen). The command completes as soon as the move is
   checked and played.
3. The engine thinks for up to `NODE_BUDGET` nodes, about `SLICE_USEC` per 10 Hz tick, then sends
   `EngineMoved` (move, score in centipawns from the engine's side, depth reached, nodes) and `Board`.
4. `GameOver` reports checkmate, stalemate, the 50-move rule, or too little material to mate (bare kings,
   or king and one minor piece against a king). Threefold repetition is not detected. `SHOW_BOARD`
   resends the board.

`Board` carries the FEN piece placement and the side to move, for example
`rnbqkbnr/pppp1ppp/8/4p3/4P3/8/PPPP1PPP/RNBQKBNR w`. Paste it into any FEN viewer to see the position.

The game lives in RAM. A reset ends it; `NEW_GAME` starts another.

Think time on the flight board is an estimate, not a measurement: about 2,500 instructions per search
step on the host, so a depth 3 reply (about 4,000 nodes) takes about 2 to 4 s of ticks and the
`NODE_BUDGET` cap about 10 to 15 s. Use depth 3 or 4 for a live pass.

## Commands

| Command | Arguments | Rejected with |
| --- | --- | --- |
| `NEW_GAME` | `engineSide: ChessSide`, `depth: U8` (1 to 6) | `VALIDATION_ERROR` + `BadDepth` |
| `MOVE` | `move: string size 5` (UCI) | `VALIDATION_ERROR` + `NoGame` or `IllegalMove`; `BUSY` + `EngineThinking` |
| `SHOW_BOARD` | none | never |

## Design

* `Chess.hpp` / `Chess.cpp` hold the rules and the search with no F Prime, Zephyr or heap dependency.
  The board is 0x88 with signed pieces; a move is 16 bits (from, to, promotion piece).
* The search is iterative-deepening negamax with alpha-beta and a captures-only quiescence search, run on
  an explicit frame stack (`MAX_PLY` 12) instead of recursion, so it can stop after any step and resume on
  the next tick. When the node budget runs out, the engine plays the best move of the last finished depth.
* The component is passive with `guarded` commands and a `guarded` `run` port on `rateGroup10Hz`, so it
  adds no thread and never blocks the command dispatcher for a search. Each tick reads `Os::RawTime`
  every `STEPS_PER_CHECK` steps and stops once `SLICE_USEC` has passed, or after `MAX_CHECKS` reads if
  the clock stops advancing.
* No telemetry channels, so the telemetry packet set does not change.
* Move lists live in the component (the `Search` move buffer of 768 moves and a 256-move scratch list),
  not on the caller's stack. FEN parsing and perft exist only in the tests.
* If a finished search ever has no legal move for an ongoing game, the game ends with `EngineFault`
  rather than an assert.

## Memory

| Item | Size |
| --- | --- |
| `Chess::Search` (position copy, frames, move buffer) | about 2.0 KB |
| `MoveList` scratch | 512 B |
| `Chess::Position` | 134 B |
| Component instance in total (flight build) | 2,712 B |

## Tests

`test/ut` is an F Prime component UT (`register_fprime_ut`), run with `make test-fprime-ut`:

* perft counts for the six standard positions on the Chess Programming Wiki's Perft Results page, to
  depth 4 or 5, and that each perft leaves the position unchanged;
* the start position, UCI parsing, promotions, castling, en passant, and game outcomes;
* that the search finds mate in one, Scholar's mate and a hanging queen;
* that slicing does not change the chosen move or node count;
* 20 games against a random mover: every engine move is legal, and the engine wins all 20 at depth 3;
* through the component: rejections, `BUSY` while thinking, a reply after rate-group ticks whose board
  matches a mirror position, the engine opening as white, and a full game to `GameOver`.
