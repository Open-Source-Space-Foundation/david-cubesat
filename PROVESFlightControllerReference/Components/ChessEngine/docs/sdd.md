---
title: Chess Engine
category: Other
---

# Components::ChessEngine

A small chess engine that the ground plays by command during a pass. It exists to demonstrate a delta
(patch) update: it is new code that a satellite running the base image does not have, small enough that
the SPatch delta that adds it is a few percent of a full image.

## How a game runs

1. `chessEngine.NEW_GAME WHITE|BLACK <depth>` starts a game. `GameStarted` and `Board` come down. If the
   engine plays white, it starts thinking at once.
2. The ground sends its move with `chessEngine.MOVE <uci>`, for example `e2e4`, `e1g1` (castling) or
   `e7e8q` (promotion; a missing letter means queen). The command completes as soon as the move is
   checked and played.
3. The engine thinks for up to `NODE_BUDGET` nodes, in slices of at most `SLICE_USEC` per 10 Hz tick, then
   sends `EngineMoved` (move, score in centipawns from the engine's side, depth reached, nodes) and `Board`.
4. `GameOver` reports checkmate, stalemate, the 50-move rule or bare kings. `SHOW_BOARD` resends the board.

`Board` carries the FEN piece placement and the side to move, for example
`rnbqkbnr/pppp1ppp/8/4p3/4P3/8/PPPP1PPP/RNBQKBNR w`. Paste it into any FEN viewer to see the position.

The game lives in RAM. A reset ends it; `NEW_GAME` starts another.

## Commands

| Command | Arguments | Rejected with |
| --- | --- | --- |
| `NEW_GAME` | `engineSide: ChessSide`, `depth: U8` (1 to 6) | `VALIDATION_ERROR` + `BadDepth` |
| `MOVE` | `move: string size 5` (UCI) | `VALIDATION_ERROR` + `NoGame` or `IllegalMove`; `BUSY` + `EngineThinking` |
| `SHOW_BOARD` | none | never |

## Design

* `Chess.hpp` / `Chess.cpp` hold the rules and the search with no F Prime, Zephyr or heap dependency.
  The board is 0x88 with signed pieces; a move is 16 bits.
* The search is iterative-deepening negamax with alpha-beta and a captures-only quiescence search, run on
  an explicit frame stack (`MAX_PLY` 12) instead of recursion, so it can stop after any step and resume on
  the next tick. Slicing does not change the result: the host test checks one-step slices against one long
  slice. When the node budget runs out, the engine plays the best move of the last finished depth.
* The component is passive with `guarded` commands and a `guarded` `run` port on `rateGroup10Hz`, so it
  adds no thread and never blocks the command dispatcher for a search. Each tick reads `Os::RawTime`
  every `STEPS_PER_CHECK` steps and stops after `SLICE_USEC`.
* No telemetry channels, so the telemetry packet set does not change.
* Every loop is bounded. Move lists live in the component (`Search` move buffer of 768 moves and a
  256-move scratch list), not on the caller's stack.

## Memory

| Item | Size |
| --- | --- |
| `Chess::Search` (position copy, frames, move buffer) | about 2.0 KB |
| `MoveList` scratch | 512 B |
| `Chess::Position` | 134 B |

## Tests

`test/host/run.sh` builds the core with the host compiler and checks:

* perft counts for the six standard positions on the Chess Programming Wiki's Perft Results page, to
  depth 4 or 5, and that each perft leaves the position unchanged;
* UCI parsing, promotions, castling, en passant, and game outcomes;
* that the search finds mate in one, Scholar's mate and a hanging queen;
* that slicing does not change the chosen move or node count;
* 20 games against a random mover with no illegal engine move.
