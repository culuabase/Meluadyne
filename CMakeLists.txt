cmake_minimum_required(VERSION 3.22)
project(Meluadyne VERSION 0.1.0)
set(CMAKE_CXX_STANDARD 17)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.6
    GIT_SHALLOW TRUE)
FetchContent_Declare(ARA_SDK
    GIT_REPOSITORY https://github.com/Celemony/ARA_SDK.git
    GIT_TAG releases/2.2.0
    GIT_SHALLOW TRUE
    GIT_SUBMODULES_RECURSE TRUE)
FetchContent_MakeAvailable(JUCE ARA_SDK)
juce_set_ara_sdk_path(${ara_sdk_SOURCE_DIR})

juce_add_plugin(Meluadyne
    COMPANY_NAME "Personal"
    PLUGIN_MANUFACTURER_CODE Pers
    PLUGIN_CODE Melu
    FORMATS VST3
    PRODUCT_NAME "Meluadyne"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE)  # đặt TRUE nếu muốn tự copy vào thư mục VST3 khi build local

target_sources(Meluadyne PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_compile_definitions(Meluadyne PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(Meluadyne
    PRIVATE juce::juce_audio_utils
    PUBLIC  juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# ---------------- Bản ARA (dùng trong Cubase qua Audio Extension) ----------------
juce_add_plugin(MeluadyneARA
    COMPANY_NAME "Personal"
    PLUGIN_MANUFACTURER_CODE Pers
    PLUGIN_CODE Mela
    FORMATS VST3
    PRODUCT_NAME "Meluadyne ARA"
    BUNDLE_ID com.personal.meluadyne.ara
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    IS_ARA_EFFECT TRUE
    ARA_FACTORY_ID "\"com.personal.meluadyne.ara.factory.v6\""
    ARA_DOCUMENT_ARCHIVE_ID "\"com.personal.meluadyne.ara.archive.v6\""
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(MeluadyneARA PRIVATE Source/ara/AraPlugin.cpp)
target_compile_definitions(MeluadyneARA PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(MeluadyneARA
    PRIVATE juce::juce_audio_utils
    PUBLIC  juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# MSVC: đọc mã nguồn UTF-8 (chuỗi tiếng Việt trong giao diện)
foreach(tgt Meluadyne MeluadyneARA)
    target_compile_options(${tgt} PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
endforeach()
