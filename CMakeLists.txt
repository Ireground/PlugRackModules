cmake_minimum_required(VERSION 3.22)
project(PlugRackModules VERSION 1.1.1)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
if(DEFINED JUCE_LOCAL_PATH)
    add_subdirectory(${JUCE_LOCAL_PATH} juce)
else()
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.4
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# One function for the three modules: they share the look, the LFO and the editor.
function(add_module target name code midi)
    juce_add_plugin(${target}
        COMPANY_NAME "Ireground"
        PLUGIN_MANUFACTURER_CODE Irgd
        PLUGIN_CODE ${code}
        FORMATS VST3
        PRODUCT_NAME "${name}"
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT ${midi}
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD FALSE
        VST3_CATEGORIES Fx Generator)
    target_compile_definitions(${target} PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_VST3_EMULATE_MIDI_CC_WITH_PARAMETERS=0)
    target_link_libraries(${target}
        PRIVATE
            juce::juce_audio_utils
            juce::juce_dsp
        PUBLIC
            juce::juce_recommended_config_flags
            juce::juce_recommended_lto_flags
            juce::juce_recommended_warning_flags)
endfunction()

add_module(Noise "Noise" PrNz TRUE)
target_sources(Noise PRIVATE Noise/NoiseProcessor.cpp Shared/ThemePanel.cpp)

add_module(SuperOsc "SuperOsc" PrSo TRUE)
target_sources(SuperOsc PRIVATE SuperOsc/SuperOscProcessor.cpp Shared/ThemePanel.cpp)

add_module(MultiFilter "MultiFilter" PrMf FALSE)
target_sources(MultiFilter PRIVATE MultiFilter/MultiFilterProcessor.cpp Shared/ThemePanel.cpp)
