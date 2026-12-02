cmake_minimum_required(VERSION 3.20)
project(CopilotButton CXX RC)

if(NOT MINGW OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    message(FATAL_ERROR "Copilot Button only supports the MSYS2 MinGW-w64 UCRT64 (g++) toolchain.")
endif()

# ── Standart ────────────────────────────────────────────────────────
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ── Unicode zorunlu tanımlar ─────────────────────────────────────────
add_compile_definitions(UNICODE _UNICODE WIN32_LEAN_AND_MEAN)

# ── Kaynak dosyaları ─────────────────────────────────────────────────
set(SOURCES
    src/main.cpp
    src/Tray.cpp
    src/AppRegister.cpp
    src/Audio.cpp
    src/KeyHookLogic.cpp
    src/KeyHook.cpp
    src/Actions.cpp
    src/MicOverlay.cpp
    src/MediaTracker.cpp
    src/Osd.cpp
    resources/app.rc
)

# ── Konsol penceresi açılmayacak (arka plan GUI/Tray) ────────────────
add_executable(CopilotButton WIN32 ${SOURCES})

# ── Include dizinleri ────────────────────────────────────────────────
target_include_directories(CopilotButton PRIVATE
    include
    resources
)

# ── Windows sistem kütüphaneleri ─────────────────────────────────────
target_link_libraries(CopilotButton PRIVATE
    user32
    shell32
    ole32
    oleaut32
    uuid
    winmm
    advapi32
    gdi32
    dwmapi
    windowsapp
    gdiplus
    shlwapi
    msimg32
)

# ── Derleyici bayrakları (MSYS2 UCRT64 g++) ───────────────────────────
target_compile_options(CopilotButton PRIVATE
    -Wall -Wextra -Werror -O2
    -flto
    -ffunction-sections
    -fdata-sections
    -mwindows
)
target_link_options(CopilotButton PRIVATE
    -mwindows
    -s
    -flto
    -Wl,--gc-sections
    -static-libgcc
    -static-libstdc++
    -static
)

# ── Çıktı adı ────────────────────────────────────────────────────────
set_target_properties(CopilotButton PROPERTIES
    OUTPUT_NAME "CopilotButton"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_CURRENT_SOURCE_DIR}"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_CURRENT_SOURCE_DIR}"
)

# ── Birim Testleri (CTest) ────────────────────────────────────────────
enable_testing()
add_executable(KeyHookTests
    tests/KeyHookTests.cpp
    src/KeyHookLogic.cpp
)
target_include_directories(KeyHookTests PRIVATE include)
target_compile_options(KeyHookTests PRIVATE -Wall -Wextra -Werror -O2)
target_link_options(KeyHookTests PRIVATE -static-libgcc -static-libstdc++ -static)
set_target_properties(KeyHookTests PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests"
)
add_test(NAME KeyHookTests COMMAND KeyHookTests)
