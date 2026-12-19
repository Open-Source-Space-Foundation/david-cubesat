// ======================================================================
// \title  Chess.hpp
// \brief  Framework-free chess rules and a resumable alpha-beta search
//
// The board is 0x88: square = rank * 16 + file, a1 = 0, h8 = 0x77.
// Pieces are signed: positive white, negative black.
// No heap, no recursion in flight code, every loop bounded.
// ======================================================================

#ifndef COMPONENTS_CHESS_HPP
#define COMPONENTS_CHESS_HPP

#include <cstdint>

namespace Chess {

enum PieceType : int8_t { EMPTY = 0, PAWN = 1, KNIGHT = 2, BISHOP = 3, ROOK = 4, QUEEN = 5, KING = 6 };

//! Castling rights, as bits of Position::castle
enum CastleRight : uint8_t { WHITE_OO = 1, WHITE_OOO = 2, BLACK_OO = 4, BLACK_OOO = 8 };

//! from | to << 6 | promotion << 12, squares 0..63 (a1 = 0), promotion EMPTY or KNIGHT..QUEEN
using Move = uint16_t;
constexpr Move NO_MOVE = 0;
constexpr uint8_t NO_SQUARE = 0x80;
constexpr uint8_t UCI_LENGTH = 6;         //!< "e7e8q" plus terminator
constexpr uint8_t PLACEMENT_LENGTH = 74;  //!< FEN piece placement, space, side, terminator
constexpr uint16_t MAX_MOVES = 256;       //!< more than the most pseudo-legal moves any position has
using MoveList = Move[MAX_MOVES];

//! 0x88 square of a 0..63 square
inline uint8_t square88(unsigned s64) {
    return static_cast<uint8_t>(((s64 >> 3) << 4) | (s64 & 7));
}
//! 0..63 square of a 0x88 square
inline unsigned square64(unsigned s88) {
    return (s88 >> 4) * 8 + (s88 & 7);
}
inline uint8_t moveFrom(Move m) {
    return square88(m & 0x3F);
}
inline uint8_t moveTo(Move m) {
    return square88((m >> 6) & 0x3F);
}
inline uint8_t movePromotion(Move m) {
    return static_cast<uint8_t>(m >> 12);
}

enum class Outcome : uint8_t { ONGOING, WHITE_WINS, BLACK_WINS, DRAW };

struct Undo {
    int8_t moved;
    int8_t captured;
    uint8_t castle;
    uint8_t ep;
    uint8_t halfmove;
};

//! A position. Fields are public for the search and tests; king[] must track the kings in sq[].
struct Position {
    int8_t sq[128];
    int8_t side;       //!< +1 white to move, -1 black to move
    uint8_t castle;    //!< CastleRight bits
    uint8_t ep;        //!< en passant target square or NO_SQUARE
    uint8_t halfmove;  //!< plies since the last capture or pawn move
    uint8_t king[2];   //!< [0] white king square, [1] black king square

    //! The standard starting position, white to move
    void reset();

    bool attacked(uint8_t square, int8_t by) const;
    bool inCheck() const;
    //! Pseudo-legal moves into out[0..cap); stops at cap
    uint16_t generate(Move* out, uint16_t cap, bool capturesOnly) const;
    Undo make(Move m);
    void unmake(Move m, const Undo& u);
    //! Makes m; if it leaves the mover in check, unmakes it and returns false
    bool makeLegal(Move m, Undo& u);
    //! Legal moves into out; returns the count. out is caller memory so flight threads keep it off their stacks
    uint16_t legalMoves(MoveList& out) const;
    //! Centipawns from the side to move's point of view
    int16_t evaluate() const;
    Outcome outcome(MoveList& scratch) const;
    //! Writes "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w"; out holds PLACEMENT_LENGTH bytes
    void placement(char* out) const;
    //! Parses UCI "e2e4" / "e7e8q" and accepts it only if legal; a missing promotion means queen
    bool parseLegal(const char* uci, Move& out, MoveList& scratch) const;
    //! Like parseLegal, then plays the move
    bool playUci(const char* uci, MoveList& scratch);
};

//! Writes the UCI spelling of m; out holds UCI_LENGTH bytes
void moveToUci(Move m, char* out);

//! Iterative-deepening alpha-beta with quiescence, run in bounded slices.
//! start() copies the position, step() advances at most `units` steps, so a
//! caller can spread one search over many rate-group ticks.
class Search {
  public:
    static constexpr uint8_t MAX_PLY = 12;
    static constexpr uint16_t MOVE_BUFFER = 768;
    static constexpr int16_t MATE = 30000;

    void start(const Position& p, uint8_t maxDepth, uint32_t nodeBudget);
    //! Abandons a running search
    void stop() { m_running = false; }
    //! Runs at most `units` steps; returns true once the search has finished
    bool step(uint32_t units);
    bool running() const { return m_running; }
    Move best() const { return m_best; }
    int16_t score() const { return m_score; }
    uint32_t nodes() const { return m_nodes; }
    uint8_t depth() const { return m_doneDepth; }

  private:
    struct Frame {
        int16_t alpha;
        int16_t beta;
        int16_t best;
        uint16_t first;
        uint16_t end;
        uint16_t next;
        Move cur;
        Undo undo;
        uint8_t depth;  //!< remaining full-width depth; 0 = quiescence
        uint8_t legal;
    };

    void beginIteration();
    void enter(int16_t alpha, int16_t beta, uint8_t depth);
    void advance();
    void finishFrame();
    void order(uint16_t first, uint16_t end);
    int16_t orderKey(Move m) const;

    Position m_pos;
    Frame m_frames[MAX_PLY];
    Move m_moves[MOVE_BUFFER];
    uint32_t m_nodes = 0;
    uint32_t m_budget = 0;
    Move m_best = NO_MOVE;
    Move m_iterBest = NO_MOVE;
    int16_t m_score = 0;
    uint8_t m_ply = 0;
    uint8_t m_iter = 0;
    uint8_t m_maxDepth = 0;
    uint8_t m_doneDepth = 0;
    bool m_running = false;
};

}  // namespace Chess

#endif
