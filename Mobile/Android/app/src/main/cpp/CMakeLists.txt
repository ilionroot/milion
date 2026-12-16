# Biblioteca nativa do app Android: o motor do Milion (mesmo código do plugin, sem a interface)
# e os módulos do JUCE que ele usa. O nome precisa ser juce_jni (é o que com.rmsl.juce.Java carrega).
cmake_minimum_required(VERSION 3.22)
project(milion_android LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
get_filename_component(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../../../.." ABSOLUTE)

# JUCE: -DJUCE_DIR, ou deps/JUCE da raiz, ou baixa a mesma versão do plugin (só o código).
if(NOT JUCE_DIR)
    if(EXISTS "${REPO_ROOT}/deps/JUCE/modules")
        set(JUCE_DIR "${REPO_ROOT}/deps/JUCE")
    else()
        include(FetchContent)
        FetchContent_Declare(JUCE
            GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
            GIT_TAG 8.0.17-security
            GIT_SHALLOW TRUE
            SOURCE_SUBDIR nao-adicionar)
        FetchContent_MakeAvailable(JUCE)
        set(JUCE_DIR "${juce_SOURCE_DIR}")
    endif()
endif()
set(M "${JUCE_DIR}/modules")

add_library(cpufeatures STATIC "${ANDROID_NDK}/sources/android/cpufeatures/cpu-features.c")
target_include_directories(cpufeatures PUBLIC "${ANDROID_NDK}/sources/android/cpufeatures")

set(JUCE_MODULES juce_core juce_events juce_data_structures juce_graphics juce_gui_basics juce_gui_extra
                 juce_audio_basics juce_audio_devices juce_audio_formats juce_audio_processors
                 juce_audio_processors_headless juce_cryptography juce_dsp)

add_library(juce_jni SHARED
    MilionJni.cpp
    "${REPO_ROOT}/Source/mobile/MobileEngine.cpp"
    "${REPO_ROOT}/Source/mobile/LiveEngine.cpp"
    "${REPO_ROOT}/Source/Parameters.cpp"
    "${REPO_ROOT}/Source/PluginProcessor.cpp"
    "${REPO_ROOT}/Source/Presets.cpp"
    "${REPO_ROOT}/Source/SeparationSession.cpp"
    "${REPO_ROOT}/Source/dsp/Separation.cpp"
    "${REPO_ROOT}/Source/dsp/SeparationKernel.cpp"
    "${REPO_ROOT}/Source/dsp/SeparationKernelNeon.cpp"
    "${M}/juce_core/juce_core.cpp"
    "${M}/juce_core/juce_core_CompilationTime.cpp"
    "${M}/juce_events/juce_events.cpp"
    "${M}/juce_data_structures/juce_data_structures.cpp"
    "${M}/juce_graphics/juce_graphics.cpp"
    "${M}/juce_graphics/juce_graphics_Harfbuzz.cpp"
    "${M}/juce_graphics/juce_graphics_Sheenbidi.c"
    "${M}/juce_gui_basics/juce_gui_basics.cpp"
    "${M}/juce_gui_basics/juce_gui_basics_2.cpp"
    "${M}/juce_gui_basics/juce_gui_basics_3.cpp"
    "${M}/juce_gui_basics/juce_gui_basics_4.cpp"
    "${M}/juce_gui_basics/juce_gui_basics_5.cpp"
    "${M}/juce_gui_extra/juce_gui_extra.cpp"
    "${M}/juce_audio_basics/juce_audio_basics.cpp"
    "${M}/juce_audio_devices/juce_audio_devices.cpp"
    "${M}/juce_audio_formats/juce_audio_formats.cpp"
    "${M}/juce_audio_processors/juce_audio_processors.cpp"
    "${M}/juce_audio_processors_headless/juce_audio_processors_headless.cpp"
    "${M}/juce_audio_processors_headless/juce_audio_processors_headless_ara.cpp"
    "${M}/juce_audio_processors_headless/juce_audio_processors_headless_lv2_libs.cpp"
    "${M}/juce_cryptography/juce_cryptography.cpp"
    "${M}/juce_dsp/juce_dsp.cpp")

target_include_directories(juce_jni PRIVATE "${M}" "${REPO_ROOT}/Source"
    "${M}/juce_audio_processors_headless/format_types/VST3_SDK"
    "${M}/juce_audio_processors_headless/format_types/LV2_SDK"
    "${M}/juce_audio_processors_headless/format_types/LV2_SDK/lv2")

set(MODULE_DEFS "")
foreach(mod IN LISTS JUCE_MODULES)
    list(APPEND MODULE_DEFS "JUCE_MODULE_AVAILABLE_${mod}=1")
endforeach()

target_compile_definitions(juce_jni PRIVATE
    ${MODULE_DEFS}
    JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1
    JUCE_ANDROID=1
    JUCE_ANDROID_API_VERSION=26
    JUCE_STANDALONE_APPLICATION=1
    JUCE_USE_ANDROID_OBOE=0
    JUCE_USE_ANDROID_OPENSLES=1
    JUCE_PUSH_NOTIFICATIONS=0
    JUCE_CONTENT_SHARING=0
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_CAMERA=0
    JUCE_PLUGINHOST_VST3=0
    JUCE_PLUGINHOST_LV2=0
    JUCE_PLUGINHOST_ARA=0
    JUCE_APP_VERSION=1.0.0
    JUCE_APP_VERSION_HEX=0x10000
    MILION_HEADLESS=1
    $<$<NOT:$<CONFIG:Debug>>:NDEBUG=1>)

target_compile_options(juce_jni PRIVATE -fsigned-char -Wno-deprecated-declarations
    $<$<NOT:$<CONFIG:Debug>>:-O3>)

find_library(log-lib log)
find_library(android-lib android)
find_library(opensles-lib OpenSLES)
target_link_libraries(juce_jni PRIVATE ${log-lib} ${android-lib} ${opensles-lib} cpufeatures)
