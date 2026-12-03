# Shared Switch 1 / Switch 2 .nro packaging. Included after the target is set up.
# The toolchain usually provides NX_ELF2NRO_EXE / NX_NACPTOOL_EXE; fall back to
# the devkitPro tools directory so a manually configured build also works.

set(_gradius_elf2nro "${NX_ELF2NRO_EXE}")
if(NOT _gradius_elf2nro)
  set(_gradius_elf2nro "${DKP}/tools/bin/elf2nro")
endif()
set(_gradius_nacptool "${NX_NACPTOOL_EXE}")
if(NOT _gradius_nacptool)
  set(_gradius_nacptool "${DKP}/tools/bin/nacptool")
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/icon.jpg")
  set(_gradius_icon_default "${CMAKE_CURRENT_SOURCE_DIR}/icon.jpg")
elseif(NX_DEFAULT_ICON)
  set(_gradius_icon_default "${NX_DEFAULT_ICON}")
else()
  set(_gradius_icon_default "${DKP}/libnx/default_icon.jpg")
endif()
set(NRO_ICON "${_gradius_icon_default}" CACHE FILEPATH "256x256 JPEG icon")

add_custom_command(OUTPUT gradius.nacp
  COMMAND "${_gradius_nacptool}" --create "${NRO_NAME}" "${NRO_AUTHOR}" "${NRO_VERSION}" gradius.nacp
  VERBATIM)
add_custom_command(OUTPUT gradius.nro
  COMMAND "${_gradius_elf2nro}" $<TARGET_FILE:gradius> gradius.nro --icon=${NRO_ICON} --nacp=gradius.nacp
  DEPENDS gradius gradius.nacp ${NRO_ICON}
  VERBATIM)
add_custom_target(gradius_nro ALL DEPENDS gradius.nro)
