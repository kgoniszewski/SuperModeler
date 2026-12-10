# Developer tools: verification probes and offline rendering, not shipped.
add_library(sm_tools_common STATIC WavFile.cpp)
target_include_directories(sm_tools_common PUBLIC .)
target_compile_features(sm_tools_common PUBLIC cxx_std_20)

add_executable(sm_stage_probe stage_probe.cpp)
target_link_libraries(sm_stage_probe PRIVATE sm_core)

add_executable(sm_render render.cpp)
target_link_libraries(sm_render PRIVATE sm_core sm_tools_common)

add_executable(sm_tonestack_probe tonestack_probe.cpp)
target_link_libraries(sm_tonestack_probe PRIVATE sm_core)

add_executable(sm_bench bench.cpp)
target_link_libraries(sm_bench PRIVATE sm_core)

add_executable(sm_blind_presets blind_presets.cpp)
target_link_libraries(sm_blind_presets PRIVATE sm_core)

add_executable(sm_factory_presets factory_presets.cpp)
target_link_libraries(sm_factory_presets PRIVATE sm_core)
