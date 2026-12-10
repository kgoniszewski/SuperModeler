juce_add_plugin(SuperModeler
    PRODUCT_NAME "SuperModeler"
    COMPANY_NAME "SuperModeler Project"
    BUNDLE_ID org.supermodeler.SuperModeler
    PLUGIN_MANUFACTURER_CODE Smdl
    PLUGIN_CODE Smd1
    FORMATS AU AUv3 VST3 Standalone
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect
    VST3_CATEGORIES Fx Distortion
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "SuperModeler needs audio input to process your guitar."
    HARDENED_RUNTIME_ENABLED TRUE
    HARDENED_RUNTIME_OPTIONS com.apple.security.device.audio-input
    # The AUv3 extension is always sandboxed; it needs these to record, to open an IR file the user
    # picks and to keep user presets in ~/Music/SuperModeler/Presets.
    APP_SANDBOX_ENABLED TRUE
    APP_SANDBOX_OPTIONS com.apple.security.device.audio-input com.apple.security.files.user-selected.read-only
        com.apple.security.assets.music.read-write)

# Factory presets, written by sm_factory_presets; index.txt gives their order and categories.
file(GLOB SM_FACTORY_PRESETS CONFIGURE_DEPENDS
    ${PROJECT_SOURCE_DIR}/resources/presets/factory/*/*.smpreset)
juce_add_binary_data(SuperModelerPresets
    HEADER_NAME SuperModelerPresets.h
    NAMESPACE SuperModelerPresets
    SOURCES ${PROJECT_SOURCE_DIR}/resources/presets/factory/index.txt ${SM_FACTORY_PRESETS})

clap_juce_extensions_plugin(TARGET SuperModeler
    CLAP_ID "org.supermodeler.SuperModeler"
    CLAP_FEATURES audio-effect distortion stereo)

target_sources(SuperModeler PRIVATE
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/AssignableParameter.cpp)

target_compile_definitions(SuperModeler PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(SuperModeler
    PRIVATE
        sm_core
        SuperModelerPresets
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Tests of the plug-in shell (state, migration, host controls), linked against the shared code.
if(SM_BUILD_TESTS)
    add_executable(sm_plugin_tests tests/test_plugin_state.cpp)
    target_link_libraries(sm_plugin_tests PRIVATE SuperModeler sm_core Catch2::Catch2WithMain)
    # The shared code keeps JUCE's headers and settings private; the test sees the same ones.
    target_include_directories(sm_plugin_tests PRIVATE $<TARGET_PROPERTY:SuperModeler,INCLUDE_DIRECTORIES>)
    target_compile_definitions(sm_plugin_tests PRIVATE $<TARGET_PROPERTY:SuperModeler,COMPILE_DEFINITIONS>)
    target_compile_features(sm_plugin_tests PRIVATE cxx_std_20)
    catch_discover_tests(sm_plugin_tests DISCOVERY_MODE PRE_TEST)
endif()
