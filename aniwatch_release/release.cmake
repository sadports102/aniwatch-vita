# Aniwatch permanent hardware-verified artwork packaging.
# The base target is deliberately kept unchanged for developer builds.
find_program(AW_RELEASE_PYTHON NAMES python3 NO_CMAKE_FIND_ROOT_PATH)
if(NOT AW_RELEASE_PYTHON)
  message(FATAL_ERROR "Aniwatch release packaging requires host python3")
endif()
if(NOT TARGET aniwatch.vpk-vpk)
  message(FATAL_ERROR "Aniwatch base VPK target is missing")
endif()
add_custom_target(aniwatch-release ALL
  COMMAND "${AW_RELEASE_PYTHON}" "${CMAKE_CURRENT_LIST_DIR}/package.py"
    "${CMAKE_BINARY_DIR}/aniwatch.vpk" "${CMAKE_BINARY_DIR}"
  BYPRODUCTS "${CMAKE_BINARY_DIR}/Aniwatch-branded.vpk"
  VERBATIM)
add_dependencies(aniwatch-release aniwatch.vpk-vpk)
