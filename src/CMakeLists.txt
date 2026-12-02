cmake_minimum_required(VERSION 3.16)
project(chocorecomp CXX)
set(CMAKE_CXX_STANDARD 17)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
file(GLOB GEN_SRC gen/*.cpp)
file(GLOB RT_SRC runtime/*.cpp)
add_executable(gradius ${RT_SRC} ${GEN_SRC})
target_include_directories(gradius PRIVATE runtime gen)
if(NINTENDO_SWITCH OR CMAKE_SYSTEM_NAME STREQUAL "NintendoSwitch")
  # Nintendo Switch homebrew (.nro): devkitA64 + libnx, mesa (EGL/OpenGL) and SDL2 (audio) from portlibs.
  #   cmake -S . -B build-nx -G Ninja -DCMAKE_TOOLCHAIN_FILE=$DEVKITPRO/cmake/Switch.cmake
  #   ninja -C build-nx            -> build-nx/gradius.nro
  set(DKP $ENV{DEVKITPRO})
  if(NOT DKP)
    set(DKP /opt/devkitpro)
  endif()
  target_compile_definitions(gradius PRIVATE __SWITCH__)
  target_include_directories(gradius PRIVATE runtime/gl ${DKP}/portlibs/switch/include ${DKP}/libnx/include)
  target_compile_options(gradius PRIVATE -O2 -fno-strict-aliasing -w -g0)
  target_link_directories(gradius PRIVATE ${DKP}/portlibs/switch/lib ${DKP}/libnx/lib)
  target_link_libraries(gradius PRIVATE SDL2 EGL glapi drm_nouveau nx m)
  set(NRO_NAME "ReBirthNX" CACHE STRING "Title shown in the homebrew menu")
  set(NRO_AUTHOR "SodaSoba1" CACHE STRING "Author shown in the homebrew menu")
  set(NRO_VERSION "0.4-nx" CACHE STRING "Version shown in the homebrew menu")
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/icon.jpg")
    set(NRO_ICON_DEFAULT "${CMAKE_CURRENT_SOURCE_DIR}/icon.jpg")
  else()
    set(NRO_ICON_DEFAULT "${DKP}/libnx/default_icon.jpg")
  endif()
  set(NRO_ICON "${NRO_ICON_DEFAULT}" CACHE FILEPATH "256x256 JPEG icon")
  add_custom_command(OUTPUT gradius.nacp
    COMMAND ${DKP}/tools/bin/nacptool --create "${NRO_NAME}" "${NRO_AUTHOR}" "${NRO_VERSION}" gradius.nacp
    VERBATIM)
  add_custom_command(OUTPUT gradius.nro
    COMMAND ${DKP}/tools/bin/elf2nro $<TARGET_FILE:gradius> gradius.nro --icon=${NRO_ICON} --nacp=gradius.nacp
    DEPENDS gradius gradius.nacp ${NRO_ICON}
    VERBATIM)
  add_custom_target(gradius_nro ALL DEPENDS gradius.nro)
else()
  message(FATAL_ERROR "ReBirthNX builds for the Nintendo Switch only: use -DCMAKE_TOOLCHAIN_FILE=$DEVKITPRO/cmake/Switch.cmake")
endif()
