# Developer tools: verification probes, not shipped.
add_executable(sm_stage_probe stage_probe.cpp)
target_link_libraries(sm_stage_probe PRIVATE sm_core)
