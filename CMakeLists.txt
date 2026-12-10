cmake_minimum_required(VERSION 3.25)

# Apple Silicon only; must be set before project().
set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "Target architectures")
set(CMAKE_OSX_DEPLOYMENT_TARGET "15.0" CACHE STRING "Minimum macOS version")

project(SuperModeler VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Local Xcode builds: sign ad hoc ("Sign to Run Locally") unless a real identity is given,
# so binaries start on Apple Silicon without a development team. Matches CI.
if(CMAKE_GENERATOR STREQUAL "Xcode")
    set(CMAKE_XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY "-" CACHE STRING "Xcode code signing identity")
    set(CMAKE_XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "" CACHE STRING "Xcode development team ID")
endif()

option(SM_BUILD_PLUGIN "Build the JUCE plug-in and standalone app" ON)
option(SM_BUILD_TESTS "Build the DSP core unit tests" ON)
option(SM_BUILD_TOOLS "Build developer verification tools" ON)

include(FetchContent)

# JSON for presets and state (MIT, header-only).
FetchContent_Declare(nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
    URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(nlohmann_json)

# DSP core: plain C++20, no JUCE dependency.
add_subdirectory(core)

if(SM_BUILD_TOOLS)
    add_subdirectory(tools)
endif()

if(SM_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(SM_BUILD_PLUGIN)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 9.0.7
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
    # CLAP: JUCE has no CLAP target of its own; the free-audio extensions wrap the JUCE plug-in.
    FetchContent_Declare(clap_juce_extensions
        GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
        GIT_TAG 6da5b6dc5b3c342c99409410c2251c3f95a0b761
        GIT_SUBMODULES_RECURSE TRUE
        PATCH_COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/patch_clap_juce_extensions.cmake)
    FetchContent_MakeAvailable(clap_juce_extensions)
    add_subdirectory(plugin)
endif()
