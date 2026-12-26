cmake_minimum_required(VERSION 3.22)
project(Terso VERSION 1.1.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

# Pruebas del motor y herramienta de línea de comandos (sin JUCE, en cualquier sistema).
enable_testing()
add_executable(TersoEngineTests tests/TersoEngineTests.cpp)
target_include_directories(TersoEngineTests PRIVATE Source)
add_test(NAME TersoEngineTests COMMAND TersoEngineTests)
add_executable(terso-cli tools/terso_cli.cpp)
target_include_directories(terso-cli PRIVATE Source)

option(TERSO_ENGINE_ONLY "Compilar solo el motor, pruebas y CLI" OFF)
if(TERSO_ENGINE_ONLY)
    return()
endif()

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.15
    GIT_SHALLOW ON)
FetchContent_MakeAvailable(JUCE)

if(APPLE)
    set(TERSO_FORMATS AU Standalone)
else()
    set(TERSO_FORMATS VST3 Standalone)
endif()

juce_add_plugin(Terso
    COMPANY_NAME "Manuel"
    PLUGIN_MANUFACTURER_CODE Mnul
    PLUGIN_CODE Trso
    FORMATS ${TERSO_FORMATS}
    PRODUCT_NAME "Terso"
    BUNDLE_ID "com.manuel.terso"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(Terso PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_include_directories(Terso PUBLIC Source)
target_compile_definitions(Terso PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(Terso
    PRIVATE
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Pruebas del plugin completo: guardar y reabrir, tiempo real frente a bounce, captura de la interfaz.
add_executable(TersoPluginTests tests/TersoPluginTests.cpp)
target_link_libraries(TersoPluginTests PRIVATE Terso juce::juce_audio_utils)
add_test(NAME TersoPluginTests COMMAND TersoPluginTests)
