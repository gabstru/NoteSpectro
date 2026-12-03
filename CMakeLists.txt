cmake_minimum_required(VERSION 3.22)

set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "" FORCE)

project(NoteSpectro VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Se hai già JUCE 8 in locale, commenta FetchContent e usa:
# add_subdirectory(/percorso/a/JUCE JUCE)
include(FetchContent)
FetchContent_Declare(
        JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.4
        GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(NoteSpectro
        COMPANY_NAME                "Bucaaa"
        IS_SYNTH                    FALSE
        NEEDS_MIDI_INPUT            FALSE
        NEEDS_MIDI_OUTPUT           FALSE
        IS_MIDI_EFFECT              FALSE
        EDITOR_WANTS_KEYBOARD_FOCUS FALSE
        COPY_PLUGIN_AFTER_BUILD     TRUE
        PLUGIN_MANUFACTURER_CODE    Nspc
        PLUGIN_CODE                 Ns01
        FORMATS                     AU VST3 Standalone
        PRODUCT_NAME                "Balaustra"
)

target_sources(NoteSpectro
        PRIVATE
        Source/AudioCaptureEngine.h
        Source/AudioCaptureEngine.cpp
        Source/CqtAnalyzer.h
        Source/CqtAnalyzer.cpp
        Source/ChordIdentifier.h
        Source/SpectrogramView.h
        Source/SpectrogramView.cpp
        Source/PluginProcessor.h
        Source/PluginProcessor.cpp
        Source/PluginEditor.h
        Source/PluginEditor.cpp
)

target_compile_definitions(NoteSpectro
        PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(NoteSpectro
        PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)