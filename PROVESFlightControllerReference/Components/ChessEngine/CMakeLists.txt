# Chess core (Chess.cpp) is framework-free; ChessEngine.cpp wraps it as an F Prime component.
# test/ut covers the core (perft, rules, search) and the component.
register_fprime_library(
    AUTOCODER_INPUTS
        "${CMAKE_CURRENT_LIST_DIR}/ChessEngine.fpp"
    SOURCES
        "${CMAKE_CURRENT_LIST_DIR}/Chess.cpp"
        "${CMAKE_CURRENT_LIST_DIR}/ChessEngine.cpp"
)

register_fprime_ut(
    AUTOCODER_INPUTS
        "${CMAKE_CURRENT_LIST_DIR}/ChessEngine.fpp"
    SOURCES
        "${CMAKE_CURRENT_LIST_DIR}/test/ut/ChessCoreTest.cpp"
        "${CMAKE_CURRENT_LIST_DIR}/test/ut/ChessEngineTestMain.cpp"
        "${CMAKE_CURRENT_LIST_DIR}/test/ut/ChessEngineTester.cpp"
    UT_AUTO_HELPERS
)
