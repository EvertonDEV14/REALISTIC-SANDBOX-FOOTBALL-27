cmake_minimum_required(VERSION 3.21)

project(RealisticSandboxFootball27
  VERSION 0.2.0
  DESCRIPTION "REALISTIC SANDBOX FOOTBALL 27 - simulador de futebol 2D sandbox"
  LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(RSF_BUILD_TESTS "Build the unit tests (rsf_tests)" ON)
option(RSF_STATIC_RUNTIME "Link the C/C++ runtime statically on Windows" ON)
set(RSF_RAYLIB_SOURCE_DIR "" CACHE PATH "Local raylib 5.5 source tree (skips the download)")

if(MSVC AND RSF_STATIC_RUNTIME)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# ---------------------------------------------------------------------------
# raylib 5.5 (zlib license)
# ---------------------------------------------------------------------------
include(FetchContent)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_GAMES OFF CACHE BOOL "" FORCE)
set(CUSTOMIZE_BUILD ON CACHE BOOL "" FORCE)          # lets us toggle raylib features below
set(SUPPORT_FILEFORMAT_JPG ON CACHE BOOL "" FORCE)    # JPG/JPEG import (crests, minifaces)
# Other image formats accepted by the media import (converted to PNG when
# imported, so the rest of the game only ever reads PNG and JPG).
set(SUPPORT_FILEFORMAT_BMP ON CACHE BOOL "" FORCE)
set(SUPPORT_FILEFORMAT_TGA ON CACHE BOOL "" FORCE)
set(SUPPORT_FILEFORMAT_GIF ON CACHE BOOL "" FORCE)    # first frame of animated GIFs
set(SUPPORT_FILEFORMAT_QOI ON CACHE BOOL "" FORCE)
set(SUPPORT_FILEFORMAT_PSD ON CACHE BOOL "" FORCE)    # flattened image (needs "maximize compatibility")
set(SUPPORT_FILEFORMAT_MP3 ON CACHE BOOL "" FORCE)
set(SUPPORT_FILEFORMAT_OGG ON CACHE BOOL "" FORCE)
set(SUPPORT_FILEFORMAT_WAV ON CACHE BOOL "" FORCE)
set(SUPPORT_FILEFORMAT_FLAC ON CACHE BOOL "" FORCE)
set(SUPPORT_FILEFORMAT_XM OFF CACHE BOOL "" FORCE)     # tracker formats are not used
set(SUPPORT_FILEFORMAT_MOD OFF CACHE BOOL "" FORCE)
set(SUPPORT_SCREEN_CAPTURE OFF CACHE BOOL "" FORCE)      # F12 is handled by the game (saves/screenshots)
set(SUPPORT_GIF_RECORDING OFF CACHE BOOL "" FORCE)
if(RSF_RAYLIB_SOURCE_DIR)
  set(FETCHCONTENT_SOURCE_DIR_RAYLIB "${RSF_RAYLIB_SOURCE_DIR}" CACHE PATH "" FORCE)
endif()
FetchContent_Declare(raylib
  GIT_REPOSITORY https://github.com/raysan5/raylib.git
  GIT_TAG 5.5
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(raylib)

# ---------------------------------------------------------------------------
# Game core library (everything except main.cpp; shared with the tests)
# ---------------------------------------------------------------------------
file(GLOB_RECURSE RSF_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")
list(REMOVE_ITEM RSF_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp")

add_library(rsf_core STATIC ${RSF_SOURCES})
target_include_directories(rsf_core PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/src"
  "${CMAKE_CURRENT_SOURCE_DIR}/third_party")
target_link_libraries(rsf_core PUBLIC raylib)
target_compile_definitions(rsf_core PUBLIC
  RSF_VERSION="${PROJECT_VERSION}"
  RSF_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
  RSF_VERSION_MINOR=${PROJECT_VERSION_MINOR}
  RSF_VERSION_PATCH=${PROJECT_VERSION_PATCH})

if(MSVC)
  target_compile_options(rsf_core PUBLIC /utf-8 /W3 /permissive-)
  target_compile_definitions(rsf_core PUBLIC _CRT_SECURE_NO_WARNINGS NOMINMAX)
else()
  target_compile_options(rsf_core PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
endif()

if(WIN32)
  target_link_libraries(rsf_core PUBLIC comdlg32 shell32 ole32)
endif()

# ---------------------------------------------------------------------------
# Executable: "REALISTIC SANDBOX FOOTBALL 27(.exe)"
# ---------------------------------------------------------------------------
set(RSF_EXE_SOURCES src/main.cpp)
if(WIN32)
  # Icon + version information (the .rc is generated with the absolute icon path)
  set(RSF_ICON_FILE "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/rsf27.ico")
  configure_file("${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/rsf27.rc.in" "${CMAKE_CURRENT_BINARY_DIR}/rsf27.rc" @ONLY)
  list(APPEND RSF_EXE_SOURCES "${CMAKE_CURRENT_BINARY_DIR}/rsf27.rc")
endif()
add_executable(rsf27 WIN32 ${RSF_EXE_SOURCES})
target_link_libraries(rsf27 PRIVATE rsf_core)
set_target_properties(rsf27 PROPERTIES OUTPUT_NAME "REALISTIC SANDBOX FOOTBALL 27")

if(MSVC)
  target_link_options(rsf27 PRIVATE /ENTRY:mainCRTStartup)
elseif(WIN32 AND RSF_STATIC_RUNTIME)
  target_link_options(rsf27 PRIVATE -static -static-libgcc -static-libstdc++)
endif()

# Make the build folder self-contained (assets, data and config next to the binary)
add_custom_command(TARGET rsf27 POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/assets" "$<TARGET_FILE_DIR:rsf27>/assets"
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/data" "$<TARGET_FILE_DIR:rsf27>/data"
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/config" "$<TARGET_FILE_DIR:rsf27>/config"
  COMMENT "Copiando assets/, data/ e config/ para a pasta do executável")

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(RSF_BUILD_TESTS)
  enable_testing()
  file(GLOB RSF_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp")
  add_executable(rsf_tests ${RSF_TEST_SOURCES})
  target_link_libraries(rsf_tests PRIVATE rsf_core)
  if(WIN32 AND NOT MSVC AND RSF_STATIC_RUNTIME)
    target_link_options(rsf_tests PRIVATE -static -static-libgcc -static-libstdc++)
  endif()
  add_test(NAME rsf_tests COMMAND rsf_tests --root "${CMAKE_CURRENT_SOURCE_DIR}")
endif()

# ---------------------------------------------------------------------------
# Install / package (portable ZIP)
# ---------------------------------------------------------------------------
install(TARGETS rsf27 RUNTIME DESTINATION .)
install(DIRECTORY assets data config DESTINATION .)
install(FILES README.md THIRD_PARTY_NOTICES.md DESTINATION .)
install(FILES saves/README.md DESTINATION saves)

set(CPACK_GENERATOR "ZIP")
set(CPACK_PACKAGE_NAME "RSF27")
set(CPACK_PACKAGE_FILE_NAME "RSF27-${PROJECT_VERSION}-${CMAKE_SYSTEM_NAME}")
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY ON)
include(CPack)
