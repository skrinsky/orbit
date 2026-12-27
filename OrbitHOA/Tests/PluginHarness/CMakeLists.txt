# Test host for Orbit HOA: loads the built plugins (VST3 / AU) and checks them.
#
#   cmake -S OrbitHOA/Tests/PluginHarness -B <build dir> -DCMAKE_BUILD_TYPE=Release
#   cmake --build <build dir> -j8
#   <build dir>/OrbitHarness_artefacts/Release/OrbitHarness <command>
#
# Commands: layouts | params <plugin path> | rotation | foa | all
cmake_minimum_required (VERSION 3.22)
project (OrbitHarness VERSION 0.1)

set (JUCE_DIR "$ENV{HOME}/JUCE" CACHE PATH "JUCE checkout")
add_subdirectory (${JUCE_DIR} ${CMAKE_BINARY_DIR}/JUCE)

juce_add_console_app (OrbitHarness PRODUCT_NAME "OrbitHarness")
target_sources (OrbitHarness PRIVATE Main.cpp)
juce_generate_juce_header (OrbitHarness)
target_include_directories (OrbitHarness PRIVATE ../../Source)
target_compile_definitions (OrbitHarness PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries (OrbitHarness PRIVATE
    juce::juce_audio_processors juce::juce_audio_formats juce::juce_gui_basics
    juce::juce_recommended_config_flags juce::juce_recommended_warning_flags
    "-framework CoreAudioKit")

# Processor-level tests: Orbit HOA's own source compiled in (no plugin wrapper), so
# tests can reach internals the host can't (the timing in use, Learn, ...).
#   <build dir>/OrbitProcTest_artefacts/Release/OrbitProcTest
juce_add_console_app (OrbitProcTest PRODUCT_NAME "OrbitProcTest")
target_sources (OrbitProcTest PRIVATE ProcTest.cpp
    ../../Source/PluginProcessor.cpp ../../Source/PluginEditor.cpp ../../Source/SphereVisualizer.cpp)
juce_generate_juce_header (OrbitProcTest)
target_include_directories (OrbitProcTest PRIVATE ../../Source)
target_compile_definitions (OrbitProcTest PRIVATE
    JucePlugin_Name="Orbit HOA" JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries (OrbitProcTest PRIVATE
    juce::juce_audio_utils juce::juce_audio_processors
    juce::juce_recommended_config_flags)
