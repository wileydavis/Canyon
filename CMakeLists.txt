cmake_minimum_required(VERSION 3.22)

# EchoT8pe: the instrument with a window. (The instrument inside it is the one the rest of this repository calls
# Canyon. The command-line Canyon, its tests and its tools are built by ./build.sh and ./build_tools.sh as before,
# and need none of this.)
project(EchoT8peApp VERSION 0.11.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# JUCE lives in ./JUCE (build_app.sh clones it on first run, at the tag SF-000 uses).
add_subdirectory(JUCE)

juce_add_gui_app(EchoT8pe
    PRODUCT_NAME                "EchoT8pe"
    COMPANY_NAME                "Strange Frequencies"
    COMPANY_WEBSITE             "https://strangefrequencies.fm"
    BUNDLE_ID                   "fm.strangefrequencies.echot8pe"
    ICON_BIG                    "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.png"
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT  "EchoT8pe records what comes into your audio interface onto its strips of tape.")

juce_add_binary_data(EchoT8peAssets SOURCES
    assets/fonts/BarlowCondensed-Medium.ttf
    assets/fonts/BarlowCondensed-SemiBold.ttf
    assets/fonts/BarlowSemiCondensed-SemiBold.ttf
    assets/wear.png)

target_sources(EchoT8pe PRIVATE
    Source/Main.cpp
    Source/Desk.cpp
    Source/Stage.cpp
    Source/Sound.cpp
    engine/Engine.cpp
    engine/Tape.cpp)
target_include_directories(EchoT8pe PRIVATE ${CMAKE_SOURCE_DIR}/Source)
target_compile_definitions(EchoT8pe PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_JACK=0
    JUCE_COREGRAPHICS_RENDER_WITH_MULTIPLE_PAINT_CALLS=1
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:EchoT8pe,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:EchoT8pe,JUCE_VERSION>")
target_link_libraries(EchoT8pe
    PRIVATE
        EchoT8peAssets
        juce::juce_audio_utils
        juce::juce_opengl
    PUBLIC
        juce::juce_recommended_config_flags)
