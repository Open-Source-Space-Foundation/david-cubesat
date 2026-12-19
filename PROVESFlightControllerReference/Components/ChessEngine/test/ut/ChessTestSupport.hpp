// Ground-test helpers for the chess core: FEN loading, perft, random legal moves, and a sliced search.
// They are test-only so the flight image carries no FEN parser and no recursion.

#ifndef Components_ChessTestSupport_HPP
#define Components_ChessTestSupport_HPP

#include <cstdint>
#include <string>

#include "PROVESFlightControllerReference/Components/ChessEngine/Chess.hpp"

namespace Chess {

namespace TestSupport {

constexpr char PIECE_CHARS[7] = {'.', 'p', 'n', 'b', 'r', 'q', 'k'};

// FEN layout checked: placement (8 ranks of [pnbrqkPNBRQK1-8], '/' between), ' ', side [wb], ' ',
// castling ('-' or [KQkq]+), ' ', en passant ('-' or [a-h][36]); the move counters are ignored.
inline bool loadFen(Position& p, const char* fen) {
    for (int i = 0; i < 128; ++i) {
        p.sq[i] = EMPTY;
    }
    p.king[0] = p.king[1] = NO_SQUARE;
    p.castle = 0;
    p.ep = NO_SQUARE;
    p.halfmove = 0;
    int rank = 7;
    int file = 0;
    const char* c = fen;
    for (int i = 0; i < 100 && *c != ' '; ++i, ++c) {
        if (*c == '\0') {
            return false;
        }
        if (*c == '/') {
            if (file != 8 || rank == 0) {
                return false;
            }
            --rank;
            file = 0;
        } else if (*c >= '1' && *c <= '8') {
            file += *c - '0';
        } else {
            const int8_t color = (*c >= 'A' && *c <= 'Z') ? 1 : -1;
            const char lower = static_cast<char>(color > 0 ? *c + ('a' - 'A') : *c);
            int8_t type = EMPTY;
            for (int8_t t = PAWN; t <= KING; ++t) {
                if (PIECE_CHARS[t] == lower) {
                    type = t;
                }
            }
            if (type == EMPTY || file > 7) {
                return false;
            }
            const uint8_t s = static_cast<uint8_t>(rank * 16 + file);
            p.sq[s] = static_cast<int8_t>(color * type);
            if (type == KING) {
                p.king[(color > 0 ? 0 : 1)] = s;
            }
            ++file;
        }
        if (file > 8) {
            return false;
        }
    }
    if (*c != ' ' || rank != 0 || file != 8 || p.king[0] == NO_SQUARE || p.king[1] == NO_SQUARE) {
        return false;
    }
    ++c;
    if (*c != 'w' && *c != 'b') {
        return false;
    }
    p.side = (*c == 'w') ? 1 : -1;
    ++c;
    if (*c != ' ') {
        return false;
    }
    ++c;
    for (int i = 0; i < 4 && *c != ' ' && *c != '\0'; ++i, ++c) {
        switch (*c) {
            case 'K':
                p.castle |= WHITE_OO;
                break;
            case 'Q':
                p.castle |= WHITE_OOO;
                break;
            case 'k':
                p.castle |= BLACK_OO;
                break;
            case 'q':
                p.castle |= BLACK_OOO;
                break;
            case '-':
                break;
            default:
                return false;
        }
    }
    if (*c == ' ') {
        ++c;
        if (c[0] >= 'a' && c[0] <= 'h' && (c[1] == '3' || c[1] == '6')) {
            p.ep = static_cast<uint8_t>((c[1] - '1') * 16 + (c[0] - 'a'));
        }
    }
    return true;
}

//! Counts leaf nodes of the legal move tree (recursive)
inline uint64_t perft(Position& p, uint8_t depth) {
    if (depth == 0) {
        return 1;
    }
    MoveList moves;
    const uint16_t count = p.generate(moves, MAX_MOVES, false);
    uint64_t total = 0;
    for (uint16_t i = 0; i < count; ++i) {
        Undo u;
        if (p.makeLegal(moves[i], u)) {
            total += perft(p, static_cast<uint8_t>(depth - 1));
            p.unmake(moves[i], u);
        }
    }
    return total;
}

inline std::string uciOf(Move m) {
    char buf[UCI_LENGTH];
    moveToUci(m, buf);
    return buf;
}

//! A deterministic pseudo-random legal move; p must have one
inline Move randomLegal(const Position& p, uint32_t& rng, MoveList& scratch) {
    const uint16_t count = p.legalMoves(scratch);
    rng = rng * 1103515245U + 12345U;
    return scratch[(rng >> 16) % count];
}

struct Thought {
    Move best;
    int16_t score;
    uint32_t nodes;
};

//! Runs a whole search in slices of `slice` steps
inline Thought think(const Position& p, uint8_t depth, uint32_t budget, uint32_t slice, Search& s) {
    s.start(p, depth, budget);
    for (int i = 0; i < 10000000 && !s.step(slice); ++i) {
    }
    return Thought{s.best(), s.score(), s.nodes()};
}

}  // namespace TestSupport

}  // namespace Chess

#endif
