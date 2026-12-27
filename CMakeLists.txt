cmake_minimum_required(VERSION 3.22)
project(Neonfang VERSION 1.0.0)
set(CMAKE_CXX_STANDARD 17)
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4)
FetchContent_MakeAvailable(JUCE)
juce_add_plugin(Neonfang PRODUCT_NAME "Neonfang" COMPANY_NAME "Neonfang Audio"
  PLUGIN_MANUFACTURER_CODE Myca PLUGIN_CODE Nfg1 FORMATS VST3 Standalone
  IS_SYNTH FALSE NEEDS_MIDI_INPUT TRUE)
juce_generate_juce_header(Neonfang)
target_sources(Neonfang PRIVATE Source/Main.cpp)
target_compile_definitions(Neonfang PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(Neonfang PRIVATE juce::juce_audio_utils juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)
