// ======================================================================
// \title  Chess.cpp
// \brief  Chess rules and resumable search (see Chess.hpp)
// ======================================================================

#include "PROVESFlightControllerReference/Components/ChessEngine/Chess.hpp"

namespace Chess {

namespace {

constexpr int8_t KNIGHT_STEPS[8] = {33, 31, 18, 14, -33, -31, -18, -14};
constexpr int8_t KING_STEPS[8] = {1, -1, 16, -16, 15, 17, -15, -17};  // first 4 orthogonal, last 4 diagonal
constexpr int16_t VALUE[7] = {0, 100, 310, 330, 500, 900, 0};
constexpr int16_t INF = 32000;
constexpr char PIECE_CHARS[7] = {'.', 'p', 'n', 'b', 'r', 'q', 'k'};
constexpr uint8_t A1 = 0x00, E1 = 0x04, H1 = 0x07, A8 = 0x70, E8 = 0x74, H8 = 0x77;

//! The starting board, a1..h1 then a2..h2 and so on; black is the mirror
constexpr int8_t BACK_RANK[8] = {ROOK, KNIGHT, BISHOP, QUEEN, KING, BISHOP, KNIGHT, ROOK};

inline bool offBoard(int s) {
    return (s & 0x88) != 0;
}
inline int8_t typeOf(int8_t piece) {
    return piece < 0 ? static_cast<int8_t>(-piece) : piece;
}
inline uint8_t colorIndex(int8_t side) {
    return side > 0 ? 0 : 1;
}
inline Move makeMove(int from, int to, int promotion) {
    return static_cast<Move>(square64(from) | (square64(to) << 6) | (promotion << 12));
}

//! Castling rights kept after a move touches `square`
uint8_t castleMask(uint8_t square) {
    switch (square) {
        case A1:
            return static_cast<uint8_t>(~WHITE_OOO);
        case H1:
            return static_cast<uint8_t>(~WHITE_OO);
        case E1:
            return static_cast<uint8_t>(~(WHITE_OO | WHITE_OOO));
        case A8:
            return static_cast<uint8_t>(~BLACK_OOO);
        case H8:
            return static_cast<uint8_t>(~BLACK_OO);
        case E8:
            return static_cast<uint8_t>(~(BLACK_OO | BLACK_OOO));
        default:
            return 0xFF;
    }
}

struct MoveSink {
    Move* out;
    uint16_t cap;
    uint16_t count;
    void add(int from, int to) {
        if (count < cap) {
            out[count++] = makeMove(from, to, 0);
        }
    }
    void addPromotions(int from, int to) {
        for (int promotion = QUEEN; promotion >= KNIGHT; --promotion) {
            if (count < cap) {
                out[count++] = makeMove(from, to, promotion);
            }
        }
    }
};

}  // namespace

void Position::reset() {
    for (int i = 0; i < 128; ++i) {
        sq[i] = EMPTY;
    }
    for (int file = 0; file < 8; ++file) {
        sq[A1 + file] = BACK_RANK[file];
        sq[A1 + 16 + file] = PAWN;
        sq[A8 - 16 + file] = -PAWN;
        sq[A8 + file] = static_cast<int8_t>(-BACK_RANK[file]);
    }
    side = 1;
    castle = WHITE_OO | WHITE_OOO | BLACK_OO | BLACK_OOO;
    ep = NO_SQUARE;
    halfmove = 0;
    king[0] = E1;
    king[1] = E8;
}

bool Position::attacked(uint8_t square, int8_t by) const {
    const int s = square;
    // A pawn of colour `by` attacks s from one rank behind s (from by's point of view).
    const int pawnFrom[2] = {s - by * 15, s - by * 17};
    for (int i = 0; i < 2; ++i) {
        if (!offBoard(pawnFrom[i]) && sq[pawnFrom[i]] == by * PAWN) {
            return true;
        }
    }
    for (int i = 0; i < 8; ++i) {
        const int n = s + KNIGHT_STEPS[i];
        if (!offBoard(n) && sq[n] == by * KNIGHT) {
            return true;
        }
        const int k = s + KING_STEPS[i];
        if (!offBoard(k) && sq[k] == by * KING) {
            return true;
        }
    }
    for (int i = 0; i < 8; ++i) {
        const int8_t slider = static_cast<int8_t>(by * (i < 4 ? ROOK : BISHOP));
        int t = s + KING_STEPS[i];
        for (int len = 0; len < 7 && !offBoard(t); ++len, t += KING_STEPS[i]) {
            if (sq[t] != EMPTY) {
                if (sq[t] == slider || sq[t] == by * QUEEN) {
                    return true;
                }
                break;
            }
        }
    }
    return false;
}

bool Position::inCheck() const {
    return attacked(king[colorIndex(side)], static_cast<int8_t>(-side));
}

uint16_t Position::generate(Move* out, uint16_t cap, bool capturesOnly) const {
    MoveSink sink{out, cap, 0};
    const int forward = 16 * side;
    const int startRank = side > 0 ? 1 : 6;
    const int lastRank = side > 0 ? 7 : 0;
    for (int s = 0; s < 128; ++s) {
        const int8_t piece = sq[s];
        if (offBoard(s) || piece * side <= 0) {
            continue;
        }
        const int8_t type = typeOf(piece);
        if (type == PAWN) {
            const int one = s + forward;
            const bool promotes = (one >> 4) == lastRank;
            if (sq[one] == EMPTY && (!capturesOnly || promotes)) {
                if (promotes) {
                    sink.addPromotions(s, one);
                } else {
                    sink.add(s, one);
                    const int two = one + forward;
                    if ((s >> 4) == startRank && sq[two] == EMPTY) {
                        sink.add(s, two);
                    }
                }
            }
            for (int side_step = -1; side_step <= 1; side_step += 2) {
                const int t = one + side_step;
                if (offBoard(t) || !(sq[t] * side < 0 || t == ep)) {
                    continue;
                }
                if (promotes) {
                    sink.addPromotions(s, t);
                } else {
                    sink.add(s, t);
                }
            }
            continue;
        }
        const bool slides = type == BISHOP || type == ROOK || type == QUEEN;
        const int8_t* steps = type == KNIGHT ? KNIGHT_STEPS : KING_STEPS;
        const int firstStep = type == BISHOP ? 4 : 0;
        const int lastStep = type == ROOK ? 4 : 8;
        for (int i = firstStep; i < lastStep; ++i) {
            int t = s + steps[i];
            for (int len = 0; len < 7 && !offBoard(t); ++len, t += steps[i]) {
                if (sq[t] * side > 0) {
                    break;
                }
                if (sq[t] != EMPTY) {
                    sink.add(s, t);
                    break;
                }
                if (!capturesOnly) {
                    sink.add(s, t);
                }
                if (!slides) {
                    break;
                }
            }
        }
        if (type == KING && !capturesOnly) {
            const int home = side > 0 ? E1 : E8;
            const uint8_t kingSide = side > 0 ? WHITE_OO : BLACK_OO;
            const uint8_t queenSide = side > 0 ? WHITE_OOO : BLACK_OOO;
            const int8_t enemy = static_cast<int8_t>(-side);
            if (s == home && !attacked(static_cast<uint8_t>(home), enemy)) {
                if ((castle & kingSide) && sq[home + 1] == EMPTY && sq[home + 2] == EMPTY &&
                    !attacked(static_cast<uint8_t>(home + 1), enemy)) {
                    sink.add(home, home + 2);
                }
                if ((castle & queenSide) && sq[home - 1] == EMPTY && sq[home - 2] == EMPTY && sq[home - 3] == EMPTY &&
                    !attacked(static_cast<uint8_t>(home - 1), enemy)) {
                    sink.add(home, home - 2);
                }
            }
        }
    }
    return sink.count;
}

Undo Position::make(Move m) {
    const uint8_t from = moveFrom(m);
    const uint8_t to = moveTo(m);
    const int8_t piece = sq[from];
    const int8_t type = typeOf(piece);
    Undo u{piece, sq[to], castle, ep, halfmove};

    halfmove = static_cast<uint8_t>(halfmove < 255 ? halfmove + 1 : 255);
    if (type == PAWN || sq[to] != EMPTY) {
        halfmove = 0;
    }
    if (type == PAWN && to == ep) {
        const int captured = to - 16 * side;
        u.captured = sq[captured];
        sq[captured] = EMPTY;
    }
    sq[to] = piece;
    sq[from] = EMPTY;
    if (type == PAWN && (to >> 4) == (side > 0 ? 7 : 0)) {
        sq[to] = static_cast<int8_t>(side * movePromotion(m));
    }
    if (type == KING) {
        king[colorIndex(side)] = to;
        if (to == from + 2) {
            sq[from + 1] = sq[from + 3];
            sq[from + 3] = EMPTY;
        } else if (to + 2 == from) {
            sq[from - 1] = sq[from - 4];
            sq[from - 4] = EMPTY;
        }
    }
    ep = (type == PAWN && (to == from + 32 || to + 32 == from)) ? static_cast<uint8_t>((from + to) / 2) : NO_SQUARE;
    castle = static_cast<uint8_t>(castle & castleMask(from) & castleMask(to));
    side = static_cast<int8_t>(-side);
    return u;
}

void Position::unmake(Move m, const Undo& u) {
    side = static_cast<int8_t>(-side);
    const uint8_t from = moveFrom(m);
    const uint8_t to = moveTo(m);
    const int8_t type = typeOf(u.moved);
    sq[from] = u.moved;
    if (type == PAWN && to == u.ep) {
        sq[to] = EMPTY;
        sq[to - 16 * side] = u.captured;
    } else {
        sq[to] = u.captured;
    }
    if (type == KING) {
        king[colorIndex(side)] = from;
        if (to == from + 2) {
            sq[from + 3] = sq[from + 1];
            sq[from + 1] = EMPTY;
        } else if (to + 2 == from) {
            sq[from - 4] = sq[from - 1];
            sq[from - 1] = EMPTY;
        }
    }
    castle = u.castle;
    ep = u.ep;
    halfmove = u.halfmove;
}

bool Position::makeLegal(Move m, Undo& u) {
    u = make(m);
    // After make() the mover is -side.
    if (attacked(king[colorIndex(static_cast<int8_t>(-side))], side)) {
        unmake(m, u);
        return false;
    }
    return true;
}

int16_t Position::evaluate() const {
    int nonPawnMaterial = 0;
    for (int s = 0; s < 128; ++s) {
        if (!offBoard(s)) {
            const int8_t type = typeOf(sq[s]);
            if (type >= KNIGHT && type <= QUEEN) {
                nonPawnMaterial += VALUE[type];
            }
        }
    }
    const bool endgame = nonPawnMaterial <= 1300;
    int total = 0;
    for (int s = 0; s < 128; ++s) {
        if (offBoard(s) || sq[s] == EMPTY) {
            continue;
        }
        const int8_t color = sq[s] > 0 ? 1 : -1;
        const int8_t type = typeOf(sq[s]);
        const int rank = color > 0 ? (s >> 4) : 7 - (s >> 4);  // ranks advanced from own back rank
        const int file = s & 7;
        const int fileCenter = file < 4 ? file : 7 - file;  // 0 edge .. 3 centre
        const int rankCenter = (s >> 4) < 4 ? (s >> 4) : 7 - (s >> 4);
        int v = VALUE[type];
        switch (type) {
            case PAWN:
                v += 4 * rank + ((fileCenter == 3 && rank >= 2) ? 10 : 0);
                break;
            case KNIGHT:
                v += 5 * (fileCenter + rankCenter) - 15;
                break;
            case BISHOP:
                v += 3 * (fileCenter + rankCenter) - 5;
                break;
            case ROOK:
                v += rank == 6 ? 15 : 0;
                break;
            case QUEEN:
                v += fileCenter + rankCenter;
                break;
            default:  // KING
                v += endgame ? 4 * (fileCenter + rankCenter) : (rank == 0 ? (fileCenter <= 1 ? 15 : 0) : -15 * rank);
                break;
        }
        total += color * v;
    }
    return static_cast<int16_t>(side * total);
}

uint16_t Position::legalMoves(MoveList& out) const {
    Position probe = *this;
    const uint16_t count = probe.generate(out, MAX_MOVES, false);
    uint16_t legal = 0;
    for (uint16_t i = 0; i < count; ++i) {
        Undo u;
        if (probe.makeLegal(out[i], u)) {
            probe.unmake(out[i], u);
            out[legal++] = out[i];
        }
    }
    return legal;
}

Outcome Position::outcome(MoveList& scratch) const {
    if (legalMoves(scratch) == 0) {
        if (!inCheck()) {
            return Outcome::DRAW;
        }
        return side > 0 ? Outcome::BLACK_WINS : Outcome::WHITE_WINS;
    }
    if (halfmove >= 100) {
        return Outcome::DRAW;
    }
    int minors = 0;
    for (int s = 0; s < 128; ++s) {
        if (offBoard(s)) {
            continue;
        }
        const int8_t type = typeOf(sq[s]);
        if (type == PAWN || type == ROOK || type == QUEEN) {
            return Outcome::ONGOING;
        }
        if (type == KNIGHT || type == BISHOP) {
            ++minors;
        }
    }
    return minors <= 1 ? Outcome::DRAW : Outcome::ONGOING;
}

void Position::placement(char* out) const {
    uint8_t n = 0;
    for (int rank = 7; rank >= 0; --rank) {
        int gap = 0;
        for (int file = 0; file < 8; ++file) {
            const int8_t piece = sq[rank * 16 + file];
            if (piece == EMPTY) {
                ++gap;
                continue;
            }
            if (gap > 0) {
                out[n++] = static_cast<char>('0' + gap);
                gap = 0;
            }
            const char c = PIECE_CHARS[typeOf(piece)];
            out[n++] = piece > 0 ? static_cast<char>(c - ('a' - 'A')) : c;
        }
        if (gap > 0) {
            out[n++] = static_cast<char>('0' + gap);
        }
        if (rank > 0) {
            out[n++] = '/';
        }
    }
    out[n++] = ' ';
    out[n++] = side > 0 ? 'w' : 'b';
    out[n] = '\0';
}

bool Position::parseLegal(const char* uci, Move& out, MoveList& scratch) const {
    for (int i = 0; i < 4; ++i) {
        const char lo = (i % 2 == 0) ? 'a' : '1';
        if (uci[i] < lo || uci[i] > lo + 7) {
            return false;
        }
    }
    const int from = (uci[1] - '1') * 16 + (uci[0] - 'a');
    const int to = (uci[3] - '1') * 16 + (uci[2] - 'a');
    int promotion = QUEEN;
    if (uci[4] != '\0') {
        promotion = EMPTY;
        for (int p = KNIGHT; p <= QUEEN; ++p) {
            if (uci[4] == PIECE_CHARS[p]) {
                promotion = p;
            }
        }
        if (promotion == EMPTY || uci[5] != '\0') {
            return false;
        }
    }
    const uint16_t count = legalMoves(scratch);
    for (uint16_t i = 0; i < count; ++i) {
        const Move m = scratch[i];
        const bool promotionMatches = movePromotion(m) == EMPTY ? uci[4] == '\0' : movePromotion(m) == promotion;
        if (moveFrom(m) == from && moveTo(m) == to && promotionMatches) {
            out = m;
            return true;
        }
    }
    return false;
}

bool Position::playUci(const char* uci, MoveList& scratch) {
    Move m = NO_MOVE;
    if (!parseLegal(uci, m, scratch)) {
        return false;
    }
    static_cast<void>(make(m));
    return true;
}

void moveToUci(Move m, char* out) {
    const uint8_t from = moveFrom(m);
    const uint8_t to = moveTo(m);
    out[0] = static_cast<char>('a' + (from & 7));
    out[1] = static_cast<char>('1' + (from >> 4));
    out[2] = static_cast<char>('a' + (to & 7));
    out[3] = static_cast<char>('1' + (to >> 4));
    out[4] = '\0';
    if (movePromotion(m) != EMPTY) {
        out[4] = PIECE_CHARS[movePromotion(m)];
        out[5] = '\0';
    }
}

// ----------------------------------------------------------------------
// Search: negamax alpha-beta on an explicit frame stack.
// Frame k searches the position after the moves m_frames[0..k-1].cur.
// ----------------------------------------------------------------------

void Search::start(const Position& p, uint8_t maxDepth, uint32_t nodeBudget) {
    m_pos = p;
    m_maxDepth = maxDepth == 0 ? 1 : (maxDepth >= MAX_PLY ? MAX_PLY - 1 : maxDepth);
    m_budget = nodeBudget;
    m_nodes = 0;
    m_best = NO_MOVE;
    m_score = 0;
    m_doneDepth = 0;
    m_iter = 1;
    m_running = true;
    beginIteration();
}

bool Search::step(uint32_t units) {
    for (uint32_t i = 0; i < units && m_running; ++i) {
        advance();
    }
    return !m_running;
}

void Search::beginIteration() {
    m_ply = 0;
    m_iterBest = NO_MOVE;
    enter(-INF, INF, m_iter);
    Frame& root = m_frames[0];
    for (uint16_t i = root.first; i < root.end; ++i) {
        if (m_moves[i] == m_best) {
            m_moves[i] = m_moves[root.first];
            m_moves[root.first] = m_best;
            break;
        }
    }
}

void Search::enter(int16_t alpha, int16_t beta, uint8_t depth) {
    Frame& f = m_frames[m_ply];
    ++m_nodes;
    f.alpha = alpha;
    f.beta = beta;
    f.depth = depth;
    f.legal = 0;
    f.first = m_ply == 0 ? 0 : m_frames[m_ply - 1].end;
    f.next = f.first;
    const uint16_t room = static_cast<uint16_t>(MOVE_BUFFER - f.first);
    if (depth == 0 || m_ply == MAX_PLY - 1) {
        // Quiescence: stand pat, then only captures and promotions.
        f.best = m_pos.evaluate();
        if (f.best > f.alpha) {
            f.alpha = f.best;
        }
        const bool cut = f.best >= beta || m_ply == MAX_PLY - 1;
        f.end = static_cast<uint16_t>(f.first + (cut ? 0 : m_pos.generate(&m_moves[f.first], room, true)));
    } else {
        f.best = -INF;
        f.end = static_cast<uint16_t>(f.first + m_pos.generate(&m_moves[f.first], room, false));
    }
    order(f.first, f.end);
}

void Search::advance() {
    Frame& f = m_frames[m_ply];
    if (f.next >= f.end || f.alpha >= f.beta) {
        finishFrame();
        return;
    }
    if (m_nodes >= m_budget && m_doneDepth > 0) {
        // Out of budget: keep the last finished iteration. m_pos is our own copy, so no unwinding is needed.
        m_running = false;
        return;
    }
    const Move m = m_moves[f.next++];
    if (!m_pos.makeLegal(m, f.undo)) {
        return;
    }
    f.cur = m;
    ++f.legal;
    const int16_t alpha = f.alpha;
    const int16_t beta = f.beta;
    const uint8_t childDepth = f.depth > 0 ? static_cast<uint8_t>(f.depth - 1) : 0;
    ++m_ply;
    enter(static_cast<int16_t>(-beta), static_cast<int16_t>(-alpha), childDepth);
}

void Search::finishFrame() {
    const Frame& f = m_frames[m_ply];
    int16_t result = f.best;
    if (f.depth > 0 && f.legal == 0) {
        // Every child is unmade here, so m_pos is this frame's position.
        result = m_pos.inCheck() ? static_cast<int16_t>(-(MATE - m_ply)) : 0;
    }
    if (m_ply == 0) {
        m_best = m_iterBest;
        m_score = result;
        m_doneDepth = m_iter;
        const bool mateFound = result >= MATE - MAX_PLY || result <= -(MATE - MAX_PLY);
        if (m_iter >= m_maxDepth || mateFound || m_nodes >= m_budget || m_best == NO_MOVE) {
            m_running = false;
        } else {
            ++m_iter;
            beginIteration();
        }
        return;
    }
    --m_ply;
    Frame& parent = m_frames[m_ply];
    m_pos.unmake(parent.cur, parent.undo);
    const int16_t score = static_cast<int16_t>(-result);
    if (score > parent.best) {
        parent.best = score;
        if (m_ply == 0) {
            m_iterBest = parent.cur;
        }
    }
    if (score > parent.alpha) {
        parent.alpha = score;
    }
}

int16_t Search::orderKey(Move m) const {
    const int8_t victim = typeOf(m_pos.sq[moveTo(m)]);
    const int8_t attacker = typeOf(m_pos.sq[moveFrom(m)]);
    int16_t key = 0;
    if (victim != EMPTY) {
        key = static_cast<int16_t>(16 * victim - attacker);
    } else if (attacker == PAWN && moveTo(m) == m_pos.ep) {
        key = static_cast<int16_t>(16 * PAWN - PAWN);
    }
    key = static_cast<int16_t>(key + 8 * movePromotion(m));  // EMPTY adds nothing
    return key;
}

void Search::order(uint16_t first, uint16_t end) {
    // Insertion sort by descending key; stable, so generation order breaks ties.
    Move* moves = m_moves;
    for (uint16_t i = static_cast<uint16_t>(first + 1); i < end; ++i) {
        const Move m = moves[i];
        const int16_t key = orderKey(m);
        uint16_t j = i;
        for (; j > first && orderKey(moves[j - 1]) < key; --j) {
            moves[j] = moves[j - 1];
        }
        moves[j] = m;
    }
}

}  // namespace Chess
