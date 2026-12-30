cmake_minimum_required(VERSION 3.25)

project(EnglishDictation VERSION 1.1.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

if(MSVC)
    # 源码包含中文字符串，MSVC 必须按 UTF-8 解析，否则会出现乱码。
    add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/utf-8> $<$<COMPILE_LANGUAGE:CXX>:/W4>)
    function(yed_set_warnings target)
        # /W4 已通过 add_compile_options 全局启用。
    endfunction()
else()
    function(yed_set_warnings target)
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endfunction()
endif()

# 允许通过 -DCMAKE_PREFIX_PATH=C:/Qt/6.8.3/msvc2022_64（Windows）
# 或 /path/to/Qt/6.x/macos（macOS）指定 Qt。
find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets Network)

add_library(yed_core STATIC
    src/core/BundledAudio.h
    src/core/BundledAudio.cpp
    src/core/DictationData.h
    src/core/DictationData.cpp
    src/core/DictationSequence.h
    src/core/DictationSequence.cpp
    src/core/VoiceSelector.h
    src/core/VoiceSelector.cpp
)
target_include_directories(yed_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(yed_core PUBLIC Qt6::Core)
yed_set_warnings(yed_core)

add_library(yed_services STATIC
    src/services/TtsClient.h
    src/services/TtsClient.cpp
    src/services/AudioPlayer.h
    src/services/AudioPlayer.cpp
    src/services/DictationController.h
    src/services/DictationController.cpp
)
target_include_directories(yed_services PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(yed_services PUBLIC yed_core Qt6::Network)
if(WIN32)
    # Windows 使用系统自带的 winmm（MCI waveaudio）播放 WAV。
    target_link_libraries(yed_services PUBLIC winmm)
endif()
yed_set_warnings(yed_services)

set(YED_AUDIO_QRC "")
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/audio.qrc")
    set(YED_AUDIO_QRC audio.qrc)
endif()

set(APP_SOURCES
    src/main.cpp
    src/ui/MainWindow.h
    src/ui/MainWindow.cpp
    src/ui/SettingsDialog.h
    src/ui/SettingsDialog.cpp
    resources.qrc
    ${YED_AUDIO_QRC}
)
if(APPLE)
    list(APPEND APP_SOURCES resources/AppIcon.icns)
    set_source_files_properties(resources/AppIcon.icns PROPERTIES MACOSX_PACKAGE_LOCATION "Resources")
endif()
if(WIN32)
    enable_language(RC)
    list(APPEND APP_SOURCES resources/AppIcon.ico resources/windows_app.rc)
endif()

add_executable(EnglishDictation MACOSX_BUNDLE WIN32 ${APP_SOURCES})
target_include_directories(EnglishDictation PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(EnglishDictation PRIVATE yed_services Qt6::Gui Qt6::Widgets Qt6::Network)
yed_set_warnings(EnglishDictation)

set_target_properties(EnglishDictation PROPERTIES
    MACOSX_BUNDLE_BUNDLE_NAME "EnglishDictation"
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.hintcnuie.EnglishDictation"
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
    MACOSX_BUNDLE_ICON_FILE "AppIcon.icns"
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/resources/Info.plist.in"
    WIN32_EXECUTABLE TRUE
)

if(APPLE)
    set_target_properties(EnglishDictation PROPERTIES
        MACOSX_DEPLOYMENT_TARGET "13.0"
        XCODE_ATTRIBUTE_MACOSX_DEPLOYMENT_TARGET "13.0"
    )
endif()

# 预生成内置离线语音的工具（不随 app 分发）
add_executable(yed_prefetch_audio tools/prefetch_audio.cpp)
target_include_directories(yed_prefetch_audio PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(yed_prefetch_audio PRIVATE yed_core Qt6::Core Qt6::Network)
yed_set_warnings(yed_prefetch_audio)

# ---------- 测试 ----------
option(YED_BUILD_TESTS "Build unit tests" ON)
if(YED_BUILD_TESTS)
    enable_testing()

    add_executable(yed_core_tests tests/test_core.cpp)
    target_link_libraries(yed_core_tests PRIVATE yed_services Qt6::Core Qt6::Network)
    target_compile_definitions(yed_core_tests PRIVATE YED_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME yed_core_tests COMMAND yed_core_tests)

    add_executable(yed_tts_client_tests tests/test_tts_client.cpp)
    target_link_libraries(yed_tts_client_tests PRIVATE yed_services Qt6::Core Qt6::Network)
    add_test(NAME yed_tts_client_tests COMMAND yed_tts_client_tests)

    add_executable(yed_dictation_flow_tests tests/test_dictation_flow.cpp)
    target_link_libraries(yed_dictation_flow_tests PRIVATE yed_services Qt6::Core Qt6::Network)
    target_compile_definitions(yed_dictation_flow_tests PRIVATE YED_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME yed_dictation_flow_tests COMMAND yed_dictation_flow_tests)
    set_tests_properties(yed_dictation_flow_tests PROPERTIES TIMEOUT 60)

    add_executable(yed_ui_smoke_tests
        tests/test_ui_smoke.cpp
        src/ui/MainWindow.h
        src/ui/MainWindow.cpp
        src/ui/SettingsDialog.h
        src/ui/SettingsDialog.cpp
        resources.qrc
        ${YED_AUDIO_QRC}
    )
    target_include_directories(yed_ui_smoke_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(yed_ui_smoke_tests PRIVATE yed_services Qt6::Gui Qt6::Widgets Qt6::Network)
    yed_set_warnings(yed_ui_smoke_tests)
    add_test(NAME yed_ui_smoke_tests COMMAND yed_ui_smoke_tests)
    set_tests_properties(yed_ui_smoke_tests PROPERTIES TIMEOUT 30 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    if(YED_AUDIO_QRC)
        add_executable(yed_offline_audio_tests
            tests/test_offline_audio.cpp
            ${YED_AUDIO_QRC}
        )
        target_include_directories(yed_offline_audio_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
        target_link_libraries(yed_offline_audio_tests PRIVATE yed_services Qt6::Core Qt6::Network)
        target_compile_definitions(yed_offline_audio_tests PRIVATE YED_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
        add_test(NAME yed_offline_audio_tests COMMAND yed_offline_audio_tests)
        set_tests_properties(yed_offline_audio_tests PROPERTIES TIMEOUT 30)

        add_executable(yed_audio_player_tests
            tests/test_audio_player.cpp
            ${YED_AUDIO_QRC}
        )
        target_include_directories(yed_audio_player_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
        target_link_libraries(yed_audio_player_tests PRIVATE yed_services Qt6::Core Qt6::Network)
        add_test(NAME yed_audio_player_tests COMMAND yed_audio_player_tests)
        set_tests_properties(yed_audio_player_tests PROPERTIES TIMEOUT 30)
    endif()
endif()