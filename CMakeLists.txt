cmake_minimum_required(VERSION 3.22)

project(Milion VERSION 1.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
if(NOT CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
endif()

# Windows: runtime do MSVC estático (o plugin não depende do "Visual C++ Redistributable").
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Fontes em UTF-8 em todas as plataformas (sem isso o MSVC estraga os acentos de "texto"_u).
if(MSVC)
    add_compile_options(/utf-8 /bigobj)
endif()

# JUCE: usa uma cópia local em deps/JUCE se existir; senão baixa a versão fixa do GitHub.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/deps/JUCE/CMakeLists.txt")
    add_subdirectory(deps/JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.17-security
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# Separação de voz (IA): núcleo de matrizes com AVX2/FMA nos x86 fora do Mac (o Mac usa o Accelerate).
set(MILION_SEP_AVX2_SOURCES "")
set(MILION_SEP_AVX2 0)
if(NOT APPLE AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64|i.86|x86)$")
    set(MILION_SEP_AVX2_SOURCES Source/dsp/SeparationKernelAvx2.cpp)
    set(MILION_SEP_AVX2 1)
    if(MSVC)
        set_source_files_properties(Source/dsp/SeparationKernelAvx2.cpp PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
    else()
        set_source_files_properties(Source/dsp/SeparationKernelAvx2.cpp PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma")
    endif()
endif()
set_source_files_properties(Source/dsp/Separation.cpp PROPERTIES COMPILE_DEFINITIONS "MILION_SEP_AVX2=${MILION_SEP_AVX2}")

juce_add_plugin(Milion
    COMPANY_NAME "Milion Audio"
    COMPANY_WEBSITE "https://github.com/ilionroot/milion"
    BUNDLE_ID "audio.milion.plugin"
    PLUGIN_MANUFACTURER_CODE Miln
    PLUGIN_CODE Mil1
    FORMATS AU VST3 Standalone
    PRODUCT_NAME "Milion"
    DESCRIPTION "Processador de voz e violao"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    AU_MAIN_TYPE kAudioUnitType_Effect
    VST3_CATEGORIES Fx Dynamics EQ Reverb
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "O Milion usa o microfone para processar sua voz ou violao em tempo real."
    BLUETOOTH_PERMISSION_ENABLED TRUE
    BLUETOOTH_PERMISSION_TEXT "O Milion usa o Bluetooth apenas para conectar dispositivos MIDI sem fio."
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(Milion PRIVATE
    Source/Parameters.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Presets.cpp
    Source/SeparationSession.cpp
    Source/dsp/Separation.cpp
    Source/dsp/SeparationKernel.cpp
    Source/dsp/SeparationKernelNeon.cpp
    ${MILION_SEP_AVX2_SOURCES}
    Source/ui/PitchEditor.cpp)

target_include_directories(Milion PRIVATE Source)

target_compile_definitions(Milion PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(Milion
    PRIVATE
        juce::juce_audio_utils
        juce::juce_cryptography
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Ferramenta de teste offline (não é instalada).
juce_add_console_app(MilionRender PRODUCT_NAME "MilionRender")
target_sources(MilionRender PRIVATE
    Tools/Render.cpp
    Tools/Shots.cpp
    Source/Parameters.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Presets.cpp
    Source/SeparationSession.cpp
    Source/dsp/Separation.cpp
    Source/dsp/SeparationKernel.cpp
    Source/dsp/SeparationKernelNeon.cpp
    ${MILION_SEP_AVX2_SOURCES}
    Source/ui/PitchEditor.cpp)
target_include_directories(MilionRender PRIVATE Source)
target_compile_definitions(MilionRender PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(MilionRender PRIVATE juce::juce_audio_utils juce::juce_cryptography juce::juce_dsp juce::juce_audio_formats
    PUBLIC juce::juce_recommended_config_flags)
set_target_properties(MilionRender PROPERTIES OSX_ARCHITECTURES arm64)

# Testes automatizados (ctest).
enable_testing()
juce_add_console_app(MilionTests PRODUCT_NAME "MilionTests")
target_sources(MilionTests PRIVATE
    Tests/MilionTests.cpp
    Source/mobile/MobileEngine.cpp
    Source/mobile/LiveEngine.cpp
    Source/Parameters.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Presets.cpp
    Source/SeparationSession.cpp
    Source/dsp/Separation.cpp
    Source/dsp/SeparationKernel.cpp
    Source/dsp/SeparationKernelNeon.cpp
    ${MILION_SEP_AVX2_SOURCES}
    Source/ui/PitchEditor.cpp)
target_include_directories(MilionTests PRIVATE Source)
target_compile_definitions(MilionTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_UNIT_TESTS=1)
target_link_libraries(MilionTests PRIVATE juce::juce_audio_utils juce::juce_cryptography juce::juce_dsp juce::juce_audio_formats
    PUBLIC juce::juce_recommended_config_flags)
# Os testes criam vários MilionProcessor (~105 KB cada) na pilha. No Windows a pilha padrão é de 1 MB
# (no Mac e no Linux, 8 MB) e o MSVC não reaproveita o espaço entre blocos: a pilha estourava.
if(MSVC)
    target_link_options(MilionTests PRIVATE /STACK:16777216)
    target_link_options(MilionRender PRIVATE /STACK:16777216)
endif()
add_test(NAME MilionTests COMMAND MilionTests)
set_tests_properties(MilionTests PROPERTIES TIMEOUT 900)
