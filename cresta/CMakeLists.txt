cmake_minimum_required(VERSION 3.22)
project(Cresta VERSION 1.1.1)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

# Motor y herramienta de línea de comandos (sin JUCE, en cualquier sistema).
enable_testing()
add_executable(CrestaEngineTests tests/EngineTests.cpp)
target_include_directories(CrestaEngineTests PRIVATE Source)
add_test(NAME CrestaEngineTests COMMAND CrestaEngineTests)
add_executable(cresta-cli tools/cresta_cli.cpp)
target_include_directories(cresta-cli PRIVATE Source)

option(CRESTA_ENGINE_ONLY "Compilar solo el motor y sus pruebas" OFF)
if(CRESTA_ENGINE_ONLY)
    return()
endif()

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.15
    GIT_SHALLOW ON)
FetchContent_MakeAvailable(JUCE)

if(APPLE)
    set(CRESTA_FORMATS AU Standalone)
else()
    set(CRESTA_FORMATS VST3)
endif()

include(Source/shared/Look.cmake)
juce_add_plugin(Cresta
    COMPANY_NAME "Manuel"
    PLUGIN_MANUFACTURER_CODE Mnul
    PLUGIN_CODE Crst
    FORMATS ${CRESTA_FORMATS}
    PRODUCT_NAME "Cresta"
    BUNDLE_ID "com.manuel.cresta"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(Cresta PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_include_directories(Cresta PUBLIC Source)
target_compile_definitions(Cresta PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(Cresta
    PRIVATE
        juce::juce_audio_utils
        LookFonts
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)

# Plugin completo: analizar, guardar y reabrir, bounce y manejo de la ventana con el ratón.
add_executable(CrestaPluginTests tests/PluginTests.cpp)
target_link_libraries(CrestaPluginTests PRIVATE Cresta LookFonts juce::juce_audio_utils)
add_test(NAME CrestaPluginTests COMMAND CrestaPluginTests)
