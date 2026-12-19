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
constexpr char PROMOTION_CHARS[4] = {'n', 'b', 'r', 'q'};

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
    const int from64 = (from >> 4) * 8 + (from & 7);
    const int to64 = (to >> 4) * 8 + (to & 7);
    return static_cast<Move>(from64 | (to64 << 6) | (promotion << 12));
}

//! Castling rights kept after a move touches `square`
uint8_t castleMask(uint8_t square) {
    switch (square) {
        case 0x00:
            return static_cast<uint8_t>(~2);
        case 0x07:
            return static_cast<uint8_t>(~1);
        case 0x04:
            return static_cast<uint8_t>(~3);
        case 0x70:
            return static_cast<uint8_t>(~8);
        case 0x77:
            return static_cast<uint8_t>(~4);
        case 0x74:
            return static_cast<uint8_t>(~12);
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
        for (int promotion = 4; promotion >= 1; --promotion) {
            if (count < cap) {
                out[count++] = makeMove(from, to, promotion);
            }
        }
    }
};

}  // namespace

void Position::reset() {
    static_cast<void>(setFen("rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1"));
}

// FEN layout checked: placement (8 ranks of [pnbrqkPNBRQK1-8], '/' between), ' ', side [wb], ' ',
// castling ('-' or [KQkq]+), ' ', en passant ('-' or [a-h][36]); the move counters are ignored.
bool Position::setFen(const char* fen) {
    for (int i = 0; i < 128; ++i) {
        sq[i] = EMPTY;
    }
    king[0] = king[1] = NO_SQUARE;
    castle = 0;
    ep = NO_SQUARE;
    halfmove = 0;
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
            sq[s] = static_cast<int8_t>(color * type);
            if (type == KING) {
                king[colorIndex(color)] = s;
            }
            ++file;
        }
        if (file > 8) {
            return false;
        }
    }
    if (*c != ' ' || rank != 0 || file != 8 || king[0] == NO_SQUARE || king[1] == NO_SQUARE) {
        return false;
    }
    ++c;
    if (*c != 'w' && *c != 'b') {
        return false;
    }
    side = (*c == 'w') ? 1 : -1;
    ++c;
    if (*c != ' ') {
        return false;
    }
    ++c;
    for (int i = 0; i < 4 && *c != ' ' && *c != '\0'; ++i, ++c) {
        switch (*c) {
            case 'K':
                castle |= 1;
                break;
            case 'Q':
                castle |= 2;
                break;
            case 'k':
                castle |= 4;
                break;
            case 'q':
                castle |= 8;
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
            ep = static_cast<uint8_t>((c[1] - '1') * 16 + (c[0] - 'a'));
        }
    }
    return true;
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
            const int home = side > 0 ? 0x04 : 0x74;
            const uint8_t kingSide = side > 0 ? 1 : 4;
            const uint8_t queenSide = side > 0 ? 2 : 8;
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
        sq[to] = static_cast<int8_t>(side * (KNIGHT - 1 + movePromotion(m)));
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

Outcome Position::outcome(MoveList& moves) const {
    Position probe = *this;
    const uint16_t count = probe.generate(moves, MAX_MOVES, false);
    bool anyLegal = false;
    for (uint16_t i = 0; i < count && !anyLegal; ++i) {
        Undo u;
        if (probe.makeLegal(moves[i], u)) {
            probe.unmake(moves[i], u);
            anyLegal = true;
        }
    }
    if (!anyLegal) {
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

bool Position::parseLegal(const char* uci, Move& out, MoveList& moves) const {
    for (int i = 0; i < 4; ++i) {
        const char lo = (i % 2 == 0) ? 'a' : '1';
        if (uci[i] < lo || uci[i] > lo + 7) {
            return false;
        }
    }
    const int from = (uci[1] - '1') * 16 + (uci[0] - 'a');
    const int to = (uci[3] - '1') * 16 + (uci[2] - 'a');
    int promotion = 4;
    if (uci[4] != '\0') {
        promotion = 0;
        for (int p = 0; p < 4; ++p) {
            if (uci[4] == PROMOTION_CHARS[p]) {
                promotion = p + 1;
            }
        }
        if (promotion == 0 || uci[5] != '\0') {
            return false;
        }
    }
    Position probe = *this;
    const uint16_t count = probe.generate(moves, MAX_MOVES, false);
    for (uint16_t i = 0; i < count; ++i) {
        const Move m = moves[i];
        const bool promotionMatches = movePromotion(m) == 0 ? uci[4] == '\0' : movePromotion(m) == promotion;
        if (moveFrom(m) != from || moveTo(m) != to || !promotionMatches) {
            continue;
        }
        Undo u;
        if (probe.makeLegal(m, u)) {
            out = m;
            return true;
        }
    }
    return false;
}

void moveToUci(Move m, char* out) {
    const uint8_t from = moveFrom(m);
    const uint8_t to = moveTo(m);
    out[0] = static_cast<char>('a' + (from & 7));
    out[1] = static_cast<char>('1' + (from >> 4));
    out[2] = static_cast<char>('a' + (to & 7));
    out[3] = static_cast<char>('1' + (to >> 4));
    out[4] = '\0';
    if (movePromotion(m) != 0) {
        out[4] = PROMOTION_CHARS[movePromotion(m) - 1];
        out[5] = '\0';
    }
}

uint64_t perft(Position& p, uint8_t depth) {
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
    f.check = m_pos.inCheck();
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
        result = f.check ? static_cast<int16_t>(-(MATE - m_ply)) : 0;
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
    key = static_cast<int16_t>(key + 8 * movePromotion(m));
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
