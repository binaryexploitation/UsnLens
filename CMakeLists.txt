cmake_minimum_required(VERSION 3.24)
project(UsnLens VERSION 1.0.0 LANGUAGES CXX)

if(NOT WIN32)
  message(FATAL_ERROR "UsnLens reads the NTFS/ReFS USN change journal and only builds on Windows.")
endif()

option(USNLENS_REQUIRE_ADMIN "Embed a manifest that asks for administrator rights (UAC) at start" ON)
option(USNLENS_BUILD_TESTS "Build the unit tests" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# Static CRT: the app is a single portable .exe with no VC++ redistributable needed.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)
set(FETCHCONTENT_QUIET ON)

# Dear ImGui (MIT) - immediate-mode GUI, rendered with Direct3D 11.
FetchContent_Declare(imgui
  GIT_REPOSITORY https://github.com/ocornut/imgui.git
  GIT_TAG        v1.92.9b
  GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(imgui)

add_library(imgui STATIC
  ${imgui_SOURCE_DIR}/imgui.cpp
  ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp
  ${imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_dx11.cpp)
target_include_directories(imgui PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_compile_definitions(imgui PUBLIC IMGUI_DISABLE_OBSOLETE_FUNCTIONS UNICODE _UNICODE)

set(USNLENS_COMMON_DEFS UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)

# ---- core: parsing, model, filtering, sorting, export (unit-tested) ----
add_library(usnlens_core STATIC
  src/core/reasons.cpp
  src/core/text.cpp
  src/core/timefmt.cpp
  src/core/usn_parse.cpp
  src/core/journal.cpp
  src/core/query.cpp
  src/core/folder_tree.cpp
  src/core/csv.cpp
  src/core/snapshot.cpp
  src/core/scanner.cpp)
target_include_directories(usnlens_core PUBLIC src)
target_compile_definitions(usnlens_core PUBLIC ${USNLENS_COMMON_DEFS})
target_compile_options(usnlens_core PRIVATE /W4 /permissive- /utf-8)

# ---- GUI app ----
if(USNLENS_REQUIRE_ADMIN)
  set(USNLENS_EXEC_LEVEL "requireAdministrator")
else()
  set(USNLENS_EXEC_LEVEL "asInvoker")
endif()
configure_file(src/app/usnlens.manifest.in ${CMAKE_CURRENT_BINARY_DIR}/usnlens.manifest @ONLY)

add_executable(UsnLens WIN32
  src/app/main.cpp
  src/app/ui.cpp
  src/app/i18n.cpp
  src/app/theme.cpp
  src/app/usnlens.rc
  ${CMAKE_CURRENT_BINARY_DIR}/usnlens.manifest)
target_link_libraries(UsnLens PRIVATE usnlens_core imgui d3d11 dxgi d3dcompiler comdlg32 shell32 ole32 dwmapi)
target_compile_options(UsnLens PRIVATE /W4 /permissive- /utf-8)
target_compile_definitions(UsnLens PRIVATE USNLENS_VERSION="${PROJECT_VERSION}")
target_link_options(UsnLens PRIVATE /MANIFESTUAC:NO)

# ---- command-line companion (same engine, scriptable, CSV out) ----
add_executable(usnlens-cli src/cli/main.cpp ${CMAKE_CURRENT_BINARY_DIR}/usnlens.manifest)
target_link_libraries(usnlens-cli PRIVATE usnlens_core)
target_compile_options(usnlens-cli PRIVATE /W4 /permissive- /utf-8)
target_link_options(usnlens-cli PRIVATE /MANIFESTUAC:NO)

# ---- tests ----
if(USNLENS_BUILD_TESTS)
  enable_testing()
  # doctest (MIT) - header only; SOURCE_SUBDIR keeps its own CMake project out of the build.
  FetchContent_Declare(doctest
    GIT_REPOSITORY https://github.com/doctest/doctest.git
    GIT_TAG        v2.4.12
    GIT_SHALLOW    TRUE
    SOURCE_SUBDIR  _not_used)
  FetchContent_MakeAvailable(doctest)

  add_executable(usnlens_tests
    tests/test_main.cpp
    tests/test_parse.cpp
    tests/test_journal.cpp
    tests/test_query.cpp
    tests/test_text_time_csv.cpp
    tests/test_snapshot.cpp)
  target_include_directories(usnlens_tests PRIVATE ${doctest_SOURCE_DIR} tests)
  target_compile_definitions(usnlens_tests PRIVATE DOCTEST_CONFIG_USE_STD_HEADERS)
  target_link_libraries(usnlens_tests PRIVATE usnlens_core)
  target_compile_options(usnlens_tests PRIVATE /W4 /permissive- /utf-8)
  add_test(NAME unit COMMAND usnlens_tests --test-suite-exclude=live)

  # Reads the real journal of the system drive; needs an elevated shell, skips itself otherwise.
  add_test(NAME live_journal COMMAND usnlens_tests --test-suite=live)
  set_tests_properties(live_journal PROPERTIES LABELS live SKIP_RETURN_CODE 77)
endif()
