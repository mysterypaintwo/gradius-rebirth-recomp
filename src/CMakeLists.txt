cmake_minimum_required(VERSION 3.16)
project(chocorecomp CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

# ---------------------------------------------------------------------------
# Choose the target explicitly. The platform sources are compiled only for the
# target they belong to: a macOS build must never pick up the Switch layer, and
# the Switch build must never pick up the desktop SDL/glad layer.
# ---------------------------------------------------------------------------
if(NINTENDO_SWITCH2)
  set(_gradius_default_target switch2)
elseif(NINTENDO_SWITCH OR CMAKE_SYSTEM_NAME STREQUAL "NintendoSwitch")
  set(_gradius_default_target switch)
elseif(APPLE)
  set(_gradius_default_target macos)
elseif(WIN32)
  set(_gradius_default_target windows)
else()
  set(_gradius_default_target linux)
endif()

set(GRADIUS_TARGET "${_gradius_default_target}" CACHE STRING
    "Build target: windows, switch, switch2, macos or linux")
set_property(CACHE GRADIUS_TARGET PROPERTY STRINGS windows switch switch2 macos linux)
if(NOT GRADIUS_TARGET MATCHES "^(windows|switch|switch2|macos|linux)$")
  message(FATAL_ERROR "GRADIUS_TARGET must be windows, switch, switch2, macos or linux (got '${GRADIUS_TARGET}')")
endif()
message(STATUS "Gradius ReBirth target: ${GRADIUS_TARGET}")

file(GLOB GEN_SRC gen/*.cpp)
file(GLOB RT_ALL runtime/*.cpp)

# Every platform layer is added explicitly below; keep the glob from picking up
# a layer that belongs to a different OS.
list(FILTER RT_ALL EXCLUDE REGEX "/gl_platform_(egl|sdl|switch)\\.cpp$")
list(FILTER RT_ALL EXCLUDE REGEX "/switch_sys\\.cpp$")
list(FILTER RT_ALL EXCLUDE REGEX "/macos_sys\\.cpp$")
list(FILTER RT_ALL EXCLUDE REGEX "/glad\\.cpp$")

add_executable(gradius ${RT_ALL} ${GEN_SRC})
target_include_directories(gradius PRIVATE runtime gen)
# Generated code reads the Switch guest memory base as a constant (see runtime/ppc.h,
# GEN_CONST_BASE). Desktop builds keep the guest memory at a fixed address instead.
if(GRADIUS_TARGET STREQUAL "switch" OR GRADIUS_TARGET STREQUAL "switch2")
  set_source_files_properties(${GEN_SRC} PROPERTIES COMPILE_DEFINITIONS GEN_CONST_BASE)
endif()
target_compile_options(gradius PRIVATE -O2 -fno-strict-aliasing -w -g0)

# ---------------------------------------------------------------------------
# Windows (native MinGW/MSVC or cross-compiled with x86_64-w64-mingw32)
# ---------------------------------------------------------------------------
if(GRADIUS_TARGET STREQUAL "windows")
  # SDL2 development package (SDL2-devel-*-mingw) location
  set(SDL2_DIR "" CACHE PATH "SDL2 mingw dev package root (x86_64-w64-mingw32 subfolder)")
  target_sources(gradius PRIVATE runtime/gl_platform_sdl.cpp runtime/glad.cpp runtime/app.rc)
  target_include_directories(gradius PRIVATE runtime/gl ${SDL2_DIR}/include)
  target_compile_definitions(gradius PRIVATE SDL_MAIN_HANDLED)
  target_link_directories(gradius PRIVATE ${SDL2_DIR}/lib)
  target_link_libraries(gradius PRIVATE SDL2 winmm -static-libgcc -static-libstdc++ -Wl,-Bstatic -lwinpthread -Wl,-Bdynamic)

# ---------------------------------------------------------------------------
# macOS: SDL2 window + Apple's Metal-backed OpenGL 4.1 core through glad.
# The window is created on the main thread (Cocoa requirement); macos_sys.cpp
# runs the guest on a large-stack thread and pumps SDL events on the main one.
# ---------------------------------------------------------------------------
elseif(GRADIUS_TARGET STREQUAL "macos")
  target_sources(gradius PRIVATE runtime/gl_platform_sdl.cpp runtime/glad.cpp runtime/macos_sys.cpp)
  target_include_directories(gradius PRIVATE runtime/gl)
  target_compile_definitions(gradius PRIVATE USE_SDL SDL_MAIN_HANDLED GL_SILENCE_DEPRECATION)

  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(SDL2 QUIET sdl2)
  endif()
  if(NOT SDL2_FOUND)
    find_library(SDL2_LIBRARY NAMES SDL2 REQUIRED)
    find_path(SDL2_INCLUDE_DIR NAMES SDL2/SDL.h REQUIRED)
    set(SDL2_LIBRARIES ${SDL2_LIBRARY})
    set(SDL2_INCLUDE_DIRS ${SDL2_INCLUDE_DIR})
    set(SDL2_LIBRARY_DIRS "")
  endif()
  target_include_directories(gradius PRIVATE ${SDL2_INCLUDE_DIRS})
  target_link_directories(gradius PRIVATE ${SDL2_LIBRARY_DIRS})
  target_link_libraries(gradius PRIVATE ${SDL2_LIBRARIES} "-framework OpenGL" "-framework Cocoa")

  # A double-clickable .app next to the plain executable. Game data and the
  # ini/log live in ~/Library/Application Support/Gradius ReBirth, so the
  # bundle itself can stay read-only.
  set(MACOS_APP_NAME "Gradius ReBirth")
  set(MACOS_APP_VERSION "1.0.0" CACHE STRING "Version in the app bundle's Info.plist")
  set(MACOS_APP_DIR "${CMAKE_BINARY_DIR}/${MACOS_APP_NAME}.app")
  configure_file("${CMAKE_CURRENT_SOURCE_DIR}/macos/Info.plist.in"
                 "${CMAKE_BINARY_DIR}/Info.plist" @ONLY)
  add_custom_command(TARGET gradius POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${MACOS_APP_DIR}/Contents/MacOS"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${MACOS_APP_DIR}/Contents/Resources"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:gradius>"
            "${MACOS_APP_DIR}/Contents/MacOS/${MACOS_APP_NAME}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_BINARY_DIR}/Info.plist"
            "${MACOS_APP_DIR}/Contents/Info.plist"
    VERBATIM)
  add_custom_target(gradius_app ALL DEPENDS gradius)

# ---------------------------------------------------------------------------
# Nintendo Switch 1 (devkitA64 + libnx, mesa EGL/OpenGL, SDL2 audio)
# ---------------------------------------------------------------------------
elseif(GRADIUS_TARGET STREQUAL "switch")

  #   cmake -S . -B build-nx -G Ninja -DCMAKE_TOOLCHAIN_FILE=$DEVKITPRO/cmake/Switch.cmake
  #   ninja -C build-nx            -> build-nx/gradius.nro
  set(DKP $ENV{DEVKITPRO})
  if(NOT DKP)
    set(DKP /opt/devkitpro)
  endif()
  target_sources(gradius PRIVATE runtime/gl_platform_switch.cpp runtime/switch_sys.cpp runtime/glad.cpp)
  target_include_directories(gradius PRIVATE runtime/gl ${DKP}/portlibs/switch/include ${DKP}/libnx/include)
  target_compile_definitions(gradius PRIVATE __SWITCH__)
  target_link_directories(gradius PRIVATE ${DKP}/portlibs/switch/lib ${DKP}/libnx/lib)
  target_link_libraries(gradius PRIVATE SDL2 EGL glapi drm_nouveau nx m)
  set(NRO_NAME "ReBirthNX" CACHE STRING "Title shown in the homebrew menu")
  set(NRO_AUTHOR "SodaSoba1, mysterypaint" CACHE STRING "Author shown in the homebrew menu")
  set(NRO_VERSION "1.0.0" CACHE STRING "Version shown in the homebrew menu")
  include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/NroPackage.cmake")

# ---------------------------------------------------------------------------
# Nintendo Switch 2 (libounce + OunceVK: EGL/OpenGL through Zink over Vulkan)
# ---------------------------------------------------------------------------
elseif(GRADIUS_TARGET STREQUAL "switch2")
  #   source $DEVKITPRO/switch2vars.sh
  #   cmake -S . -B build-nx2 -G Ninja \
  #         -DCMAKE_TOOLCHAIN_FILE=$DEVKITPRO/libounce/cmake/Switch2.cmake
  #   ninja -C build-nx2           -> build-nx2/gradius.nro
  set(DKP $ENV{DEVKITPRO})
  if(NOT DKP)
    set(DKP /opt/devkitpro)
  endif()
  target_sources(gradius PRIVATE runtime/gl_platform_switch.cpp runtime/switch_sys.cpp runtime/glad.cpp)
  target_include_directories(gradius PRIVATE runtime/gl
    ${DKP}/portlibs/switch2/include ${DKP}/portlibs/switch/include ${DKP}/libounce/include)
  target_compile_definitions(gradius PRIVATE __SWITCH__ __SWITCH2__)
  target_link_directories(gradius PRIVATE
    ${DKP}/portlibs/switch2/lib ${DKP}/portlibs/switch/lib ${DKP}/libounce/lib)
  # libEGL is a linker script that pulls in libouncevk-gl (Mesa/Zink). The
  # glapi/drm_nouveau libs in the Switch 2 portlibs are empty compatibility
  # stubs, so they are deliberately not linked here.
  target_link_libraries(gradius PRIVATE SDL2 EGL nx m)
  set(NRO_NAME "ReBirthNX2" CACHE STRING "Title shown in the homebrew menu")
  set(NRO_AUTHOR "SodaSoba1, mysterypaint" CACHE STRING "Author shown in the homebrew menu")
  set(NRO_VERSION "1.0.0" CACHE STRING "Version shown in the homebrew menu")
  include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/NroPackage.cmake")

# ---------------------------------------------------------------------------
# Linux: headless EGL by default, or a desktop SDL2 window with
# -DGRADIUS_LINUX_SDL=ON.
# ---------------------------------------------------------------------------
elseif(GRADIUS_TARGET STREQUAL "linux")
  set(GRADIUS_LINUX_SDL OFF CACHE BOOL "Build the Linux SDL2 window instead of the headless EGL layer")
  if(GRADIUS_LINUX_SDL)
    target_sources(gradius PRIVATE runtime/gl_platform_sdl.cpp)
    target_compile_definitions(gradius PRIVATE USE_SDL)
    target_link_libraries(gradius PRIVATE SDL2 GL pthread)
  else()
    target_sources(gradius PRIVATE runtime/gl_platform_egl.cpp)
    target_link_libraries(gradius PRIVATE EGL GL pthread)
  endif()
endif()
