cmake_minimum_required(VERSION 3.20)

# Версия ВК (единственный источник для PROJECT_VERSION и макроса AI_CHAT_ADDIN_VERSION в коде).
set(AI_CHAT_ADDIN_VERSION "0.1.0")

project(AIChatAddIn
    VERSION ${AI_CHAT_ADDIN_VERSION}
    LANGUAGES CXX
    DESCRIPTION "1C native add-in: Gemini multi-turn chat (stub)"
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(BOOST_ROOT "E:/boost/boost_1_84_0" CACHE PATH "Root of unpacked Boost (directory containing boost/)")

add_library(AIChatAddIn SHARED
    src/Component.cpp
    src/exports.cpp
    src/ChatAddIn.cpp
    src/GeminiChatClient.cpp
    src/BoostJsonSingle.cpp
)

target_include_directories(AIChatAddIn
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/1c-addin"
        "${BOOST_ROOT}"
)

target_compile_definitions(AIChatAddIn PRIVATE
    BOOST_ALL_NO_LIB
    "AI_CHAT_ADDIN_VERSION=\"${AI_CHAT_ADDIN_VERSION}\"")

if(WIN32)
    target_link_libraries(AIChatAddIn PRIVATE winhttp)
    target_compile_definitions(AIChatAddIn PRIVATE _WINDOWS)
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(_AI_CHAT_OUTPUT_NAME aiChatAddInWin64)
    else()
        set(_AI_CHAT_OUTPUT_NAME aiChatAddInWin32)
    endif()
    set_target_properties(AIChatAddIn PROPERTIES
        OUTPUT_NAME "${_AI_CHAT_OUTPUT_NAME}"
        WINDOWS_EXPORT_ALL_SYMBOLS ON
    )
endif()

if(MSVC)
    target_compile_options(AIChatAddIn PRIVATE /W3 /utf-8)
endif()

set_target_properties(AIChatAddIn PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib/$<CONFIG>"
)
