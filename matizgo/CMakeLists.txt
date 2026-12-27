cmake_minimum_required(VERSION 3.22)
project(MatizGo VERSION 1.3.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

# El motor (dsp/) y lo común (shared/) son los de Matiz: no se copian.
set(MATIZ_SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/../matiz/Source)

enable_testing()
add_executable(MatizGoDiagnoseTests tests/DiagnoseTests.cpp)
target_include_directories(MatizGoDiagnoseTests PRIVATE Source ${MATIZ_SOURCE})
add_test(NAME MatizGoDiagnose COMMAND MatizGoDiagnoseTests)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.15
    GIT_SHALLOW ON)
FetchContent_MakeAvailable(JUCE)

if(APPLE)
    set(MATIZGO_FORMATS AU Standalone)
else()
    set(MATIZGO_FORMATS VST3 Standalone)
endif()

juce_add_plugin(MatizGo
    COMPANY_NAME "Manuel"
    PLUGIN_MANUFACTURER_CODE Mnul
    PLUGIN_CODE MtGo
    FORMATS ${MATIZGO_FORMATS}
    PRODUCT_NAME "Matiz Go"
    BUNDLE_ID "com.manuel.matizgo"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect
    COPY_PLUGIN_AFTER_BUILD FALSE)

# Letra Inter (licencia OFL, en Assets/fonts/LICENSE.txt)
juce_add_binary_data(MatizGoAssets SOURCES
    Assets/fonts/Inter-Medium.ttf
    Assets/fonts/Inter-SemiBold.ttf
    Assets/fonts/InterDisplay-Bold.ttf)

target_sources(MatizGo PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/Night.cpp Source/Texts.cpp)
target_include_directories(MatizGo PUBLIC Source ${MATIZ_SOURCE})
target_compile_definitions(MatizGo PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(MatizGo
    PRIVATE
        MatizGoAssets
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)

add_executable(MatizGoPluginTests tests/PluginTests.cpp)
target_link_libraries(MatizGoPluginTests PRIVATE MatizGo juce::juce_audio_utils)
add_test(NAME MatizGoPluginTests COMMAND MatizGoPluginTests)
