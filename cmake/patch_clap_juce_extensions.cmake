# Run as a FetchContent PATCH_COMMAND in the clap-juce-extensions source directory (idempotent).
#
# The wrapper pairs input and output port 0 for in-place processing whenever both exist, even when
# their layouts differ (here: mono in, stereo out). CLAP requires a pair to have the same layout, and
# clap-validator fails the plug-in for it. Pair them only when the default layouts match.
set(file "src/wrapper/clap-juce-wrapper.cpp")
file(READ "${file}" text)
set(old "if (processor->getBus(!isInput, (int)index) != nullptr)")
set(new "if (auto *other = processor->getBus(!isInput, (int)index); other != nullptr && other->getDefaultLayout() == busDefaultLayout)")
string(FIND "${text}" "${new}" already)
if(already EQUAL -1)
    string(FIND "${text}" "${old}" found)
    if(found EQUAL -1)
        message(FATAL_ERROR "clap-juce-extensions patch: the in-place pairing code has changed; update cmake/patch_clap_juce_extensions.cmake")
    endif()
    string(REPLACE "${old}" "${new}" text "${text}")
    file(WRITE "${file}" "${text}")
endif()
