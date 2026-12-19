// ======================================================================
// \title  ChessEngineTestMain.cpp
// \brief  Test main for the ChessEngine component and its chess core
// ======================================================================

#include "ChessEngineTester.hpp"

TEST(ChessEngine, RejectsBadInput) {
    Components::ChessEngineTester tester;
    tester.testRejectsBadInput();
}

TEST(ChessEngine, MoveAndReply) {
    Components::ChessEngineTester tester;
    tester.testMoveAndReply();
}

TEST(ChessEngine, EngineOpensAsWhite) {
    Components::ChessEngineTester tester;
    tester.testEngineOpensAsWhite();
}

TEST(ChessEngine, PlaysAGameToTheEnd) {
    Components::ChessEngineTester tester;
    tester.testPlaysAGameToTheEnd();
}

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
