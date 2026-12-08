FetchContent_Declare(Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG v3.9.1
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(Catch2)

add_executable(sm_core_tests
    test_smoothed_value.cpp
    test_engine.cpp
    test_dsp.cpp
    test_triode_stage.cpp)

target_link_libraries(sm_core_tests PRIVATE sm_core Catch2::Catch2WithMain)

include(${catch2_SOURCE_DIR}/extras/Catch.cmake)
# PRE_TEST: list the tests when ctest runs, not as a post-build step, so a test binary that
# macOS refuses to start can't fail the whole build.
catch_discover_tests(sm_core_tests DISCOVERY_MODE PRE_TEST)
