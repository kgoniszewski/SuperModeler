add_library(sm_core STATIC
    src/Engine.cpp
    src/Oversampler.cpp
    src/TriodeStage.cpp
    src/LinearCircuit.cpp
    src/ToneStack.cpp
    src/PowerAmp.cpp
    src/TubeAmp.cpp
    src/GreenDrive.cpp
    src/amps/UsTweedBass.cpp
    src/amps/UsCleanTwin.cpp
    src/amps/BritTopBoost.cpp
    src/amps/Brit800.cpp
    src/amps/CaliRectoModern.cpp
    src/blocks/AmpModels.cpp
    src/FFT.cpp
    src/Convolver.cpp
    src/Cabinet.cpp
    src/Parameter.cpp
    src/Block.cpp
    src/Chain.cpp
    src/ChainEdit.cpp
    src/Preset.cpp
    src/PresetLibrary.cpp
    src/PitchDetector.cpp
    src/blocks/Blocks.cpp
    src/blocks/Effects.cpp)

target_include_directories(sm_core PUBLIC include)
target_link_libraries(sm_core PRIVATE nlohmann_json::nlohmann_json)
target_compile_features(sm_core PUBLIC cxx_std_20)

# Linked into shared plug-in binaries (VST3, AUv3 extension).
set_target_properties(sm_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(MSVC)
    target_compile_options(sm_core PRIVATE /W4)
else()
    target_compile_options(sm_core PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wfloat-equal)
endif()

if(APPLE)
    target_link_libraries(sm_core PUBLIC "-framework Accelerate")
endif()
