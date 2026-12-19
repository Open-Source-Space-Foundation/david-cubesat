// Tests of the framework-free chess core: move generation (perft), rules, UCI, and the sliced search.

#include <gtest/gtest.h>

#include <cstring>
#include <string>

#include "PROVESFlightControllerReference/Components/ChessEngine/Chess.hpp"

namespace {

Chess::Position fromFen(const char* fen) {
    Chess::Position p;
    EXPECT_TRUE(p.setFen(fen)) << fen;
    return p;
}

std::string uciOf(Chess::Move m) {
    char buf[Chess::UCI_LENGTH];
    Chess::moveToUci(m, buf);
    return buf;
}

Chess::Move think(const Chess::Position& p, uint8_t depth, uint32_t budget, uint32_t slice, Chess::Search& s) {
    s.start(p, depth, budget);
    for (int i = 0; i < 10000000 && !s.step(slice); ++i) {
    }
    EXPECT_FALSE(s.running());
    return s.best();
}

bool parses(const Chess::Position& p, const char* uci, std::string* played = nullptr) {
    static Chess::MoveList scratch;
    Chess::Move m = Chess::NO_MOVE;
    const bool ok = p.parseLegal(uci, m, scratch);
    if (ok && played != nullptr) {
        *played = uciOf(m);
    }
    return ok;
}

Chess::Outcome outcomeOf(const char* fen) {
    static Chess::MoveList scratch;
    return fromFen(fen).outcome(scratch);
}

Chess::Search search;

}  // namespace

struct PerftCase {
    const char* fen;
    uint8_t depth;
    uint64_t nodes;
};

// Reference counts: https://www.chessprogramming.org/Perft_Results
class Perft : public ::testing::TestWithParam<PerftCase> {};

TEST_P(Perft, MatchesReferenceAndRestoresPosition) {
    Chess::Position p = fromFen(GetParam().fen);
    const Chess::Position before = p;
    EXPECT_EQ(Chess::perft(p, GetParam().depth), GetParam().nodes);
    EXPECT_EQ(std::memcmp(&p, &before, sizeof p), 0);
}

INSTANTIATE_TEST_SUITE_P(
    ChessCore,
    Perft,
    ::testing::Values(PerftCase{"rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1", 5, 4865609ULL},
                      PerftCase{"r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1", 4, 4085603ULL},
                      PerftCase{"8/2p5/3p4/KP5r/1R3p1k/8/4P1P1/8 w - - 0 1", 5, 674624ULL},
                      PerftCase{"r3k2r/Pppp1ppp/1b3nbN/nP6/BBP1P3/q4N2/Pp1P2PP/R2Q1RK1 w kq - 0 1", 4, 422333ULL},
                      PerftCase{"rnbq1k1r/pp1Pbppp/2p5/8/2B5/8/PPP1NnPP/RNBQK2R w KQ - 1 8", 4, 2103487ULL},
                      PerftCase{"r4rk1/1pp1qppp/p1np1n2/2b1p1B1/2B1P1b1/P1NP1N2/1PP1QPPP/R4RK1 w - - 0 10", 4,
                                3894594ULL}));

TEST(ChessCore, ParsesUci) {
    Chess::Position start;
    start.reset();
    char placement[Chess::PLACEMENT_LENGTH];
    start.placement(placement);
    EXPECT_STREQ(placement, "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w");

    std::string played;
    EXPECT_TRUE(parses(start, "e2e4", &played));
    EXPECT_EQ(played, "e2e4");
    EXPECT_FALSE(parses(start, "e2e5"));
    EXPECT_FALSE(parses(start, "e1g1"));
    EXPECT_FALSE(parses(start, "z9"));
    EXPECT_FALSE(parses(start, ""));
    EXPECT_FALSE(parses(start, "e2e4x"));
    EXPECT_FALSE(parses(start, "e2e4q"));

    const Chess::Position promotion = fromFen("8/4P3/8/8/8/8/k7/4K3 w - - 0 1");
    EXPECT_TRUE(parses(promotion, "e7e8", &played));
    EXPECT_EQ(played, "e7e8q");
    EXPECT_TRUE(parses(promotion, "e7e8n", &played));
    EXPECT_EQ(played, "e7e8n");

    const Chess::Position castles = fromFen("r3k2r/8/8/8/8/8/8/R3K2R w KQkq - 0 1");
    EXPECT_TRUE(parses(castles, "e1g1"));
    EXPECT_TRUE(parses(castles, "e1c1"));
    EXPECT_TRUE(parses(fromFen("4k3/8/8/3pP3/8/8/8/4K3 w - d6 0 1"), "e5d6"));
}

TEST(ChessCore, Outcomes) {
    EXPECT_EQ(outcomeOf("6k1/5ppp/8/8/8/8/5PPP/R5K1 b - - 0 1"), Chess::Outcome::ONGOING);
    EXPECT_EQ(outcomeOf("R5k1/5ppp/8/8/8/8/5PPP/6K1 b - - 0 1"), Chess::Outcome::WHITE_WINS);
    EXPECT_EQ(outcomeOf("7k/5Q2/6K1/8/8/8/8/8 b - - 0 1"), Chess::Outcome::DRAW);
    EXPECT_EQ(outcomeOf("7k/8/6K1/8/8/8/8/6N1 b - - 0 1"), Chess::Outcome::DRAW);
}

TEST(ChessCore, FindsTactics) {
    EXPECT_EQ(uciOf(think(fromFen("6k1/5ppp/8/8/8/8/5PPP/R5K1 w - - 0 1"), 4, 50000, 1000, search)), "a1a8");
    EXPECT_GE(search.score(), Chess::Search::MATE - Chess::Search::MAX_PLY);
    EXPECT_EQ(uciOf(think(fromFen("4k3/8/8/3q4/8/8/3R4/4K3 w - - 0 1"), 3, 50000, 1000, search)), "d2d5");
    EXPECT_EQ(uciOf(think(fromFen("r1bqkb1r/pppp1ppp/2n2n2/4p2Q/2B1P3/8/PPPP1PPP/RNB1K1NR w KQkq - 4 4"), 3, 50000,
                          1000, search)),
              "h5f7");
}

TEST(ChessCore, SlicingDoesNotChangeTheResult) {
    const Chess::Position p = fromFen("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1");
    const Chess::Move whole = think(p, 4, 20000, 100000000, search);
    const uint32_t nodesWhole = search.nodes();
    EXPECT_EQ(think(p, 4, 20000, 1, search), whole);
    EXPECT_EQ(search.nodes(), nodesWhole);
}

TEST(ChessCore, BeatsARandomMoverWithLegalMoves) {
    Chess::MoveList scratch;
    uint32_t rng = 12345;
    int engineWins = 0;
    for (int game = 0; game < 20; ++game) {
        Chess::Position p;
        p.reset();
        const int8_t engineSide = game % 2 == 0 ? 1 : -1;
        for (int ply = 0; ply < 400 && p.outcome(scratch) == Chess::Outcome::ONGOING; ++ply) {
            Chess::Move m = Chess::NO_MOVE;
            if (p.side == engineSide) {
                m = think(p, 3, 20000, 2000, search);
                Chess::Move reparsed = Chess::NO_MOVE;
                ASSERT_TRUE(p.parseLegal(uciOf(m).c_str(), reparsed, scratch)) << uciOf(m);
                ASSERT_EQ(reparsed, m);
            } else {
                Chess::Move legal[Chess::MAX_MOVES];
                uint16_t k = 0;
                const uint16_t n = p.generate(scratch, Chess::MAX_MOVES, false);
                for (uint16_t i = 0; i < n; ++i) {
                    Chess::Undo u;
                    if (p.makeLegal(scratch[i], u)) {
                        p.unmake(scratch[i], u);
                        legal[k++] = scratch[i];
                    }
                }
                rng = rng * 1103515245u + 12345u;
                m = legal[(rng >> 16) % k];
            }
            Chess::Undo u;
            ASSERT_TRUE(p.makeLegal(m, u));
        }
        const Chess::Outcome o = p.outcome(scratch);
        engineWins +=
            (o == Chess::Outcome::WHITE_WINS && engineSide > 0) || (o == Chess::Outcome::BLACK_WINS && engineSide < 0);
    }
    EXPECT_EQ(engineWins, 20);
}
