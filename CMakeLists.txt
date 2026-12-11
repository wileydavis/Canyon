cmake_minimum_required(VERSION 3.22)

# Canyon, the app: the instrument with a window. (The command-line Canyon, its tests and its tools are built by
# ./build.sh and ./build_tools.sh as before, and need none of this.)
project(CanyonApp VERSION 0.6.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# JUCE lives in ./JUCE (build_app.sh clones it on first run, at the tag SF-000 uses).
add_subdirectory(JUCE)

juce_add_gui_app(Canyon
    PRODUCT_NAME                "Canyon"
    COMPANY_NAME                "Strange Frequencies"
    COMPANY_WEBSITE             "https://strangefrequencies.fm"
    BUNDLE_ID                   "fm.strangefrequencies.canyon"
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT  "Canyon records what comes into your audio interface onto its strips of tape.")

juce_add_binary_data(CanyonAssets SOURCES
    assets/fonts/BarlowCondensed-Medium.ttf
    assets/fonts/BarlowCondensed-SemiBold.ttf
    assets/wear.png)

target_sources(Canyon PRIVATE
    Source/Main.cpp
    Source/Desk.cpp
    Source/Stage.cpp
    Source/Sound.cpp
    engine/Engine.cpp
    engine/Tape.cpp)
target_include_directories(Canyon PRIVATE ${CMAKE_SOURCE_DIR}/Source)
target_compile_definitions(Canyon PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_JACK=0
    JUCE_COREGRAPHICS_RENDER_WITH_MULTIPLE_PAINT_CALLS=1
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:Canyon,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:Canyon,JUCE_VERSION>")
target_link_libraries(Canyon
    PRIVATE
        CanyonAssets
        juce::juce_audio_utils
        juce::juce_opengl
    PUBLIC
        juce::juce_recommended_config_flags)
