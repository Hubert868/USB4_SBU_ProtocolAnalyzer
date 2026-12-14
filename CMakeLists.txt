cmake_minimum_required(VERSION 3.13)

project(SBUProtocolAnalyzer)

# 告訴 SDK header 這是給 Logic 2 用的 (啟用 FrameV2)
add_definitions(-DLOGIC2)

# 產生 compile_commands.json，讓 VS Code / CLion 找得到 include
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# 自訂 CMake module 放在 cmake/
set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} ${CMAKE_CURRENT_SOURCE_DIR}/cmake)

# 自動從 GitHub 下載 Saleae AnalyzerSDK
include(ExternalAnalyzerSDK)

set(SOURCES
    src/SBUAnalyzer.cpp
    src/SBUAnalyzer.h
    src/SBUAnalyzerResults.cpp
    src/SBUAnalyzerResults.h
    src/SBUAnalyzerSettings.cpp
    src/SBUAnalyzerSettings.h
    src/SBUSimulationDataGenerator.cpp
    src/SBUSimulationDataGenerator.h
    src/SBUChecksum.cpp
    src/SBUChecksum.h
    src/SBUDecoder.cpp
    src/SBUDecoder.h
    src/SBURegisters.cpp
    src/SBURegisters.h
    src/SBUTypes.h
)

add_analyzer_plugin(${PROJECT_NAME} SOURCES ${SOURCES})

if(MSVC)
    # 中文註解以 UTF-8 存檔，讓 MSVC 正確讀取
    target_compile_options(${PROJECT_NAME} PRIVATE /utf-8)
endif()
