cmake_minimum_required(VERSION 3.22)

project(AutoFader VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.15
    GIT_SHALLOW ON)
FetchContent_MakeAvailable(JUCE)

# En macOS se compila el Audio Unit (y Standalone para pruebas rápidas).
# En otras plataformas solo VST3/Standalone, útil para comprobar que compila.
if(APPLE)
    set(AUTOFADER_FORMATS AU Standalone)
else()
    set(AUTOFADER_FORMATS VST3 Standalone)
endif()

juce_add_plugin(AutoFader
    COMPANY_NAME "Manuel"
    PLUGIN_MANUFACTURER_CODE Mnul
    PLUGIN_CODE Afdr
    FORMATS ${AUTOFADER_FORMATS}
    PRODUCT_NAME "AutoFader"
    BUNDLE_ID "com.manuel.autofader"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(AutoFader PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_include_directories(AutoFader PRIVATE Source)

target_compile_definitions(AutoFader PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(AutoFader
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Pruebas del motor (sin JUCE).
enable_testing()
add_executable(RiderEngineTests tests/RiderEngineTests.cpp)
target_include_directories(RiderEngineTests PRIVATE Source)
add_test(NAME RiderEngineTests COMMAND RiderEngineTests)
