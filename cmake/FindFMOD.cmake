# finds the FMOD core API. pass -DFMOD_ROOT=<extracted FMOD engine folder> or set the
# FMOD_ROOT environment variable
find_path(FMOD_INCLUDE_DIR fmod.hpp HINTS "${FMOD_ROOT}" ENV FMOD_ROOT PATH_SUFFIXES api/core/inc)
find_library(FMOD_LIBRARY NAMES fmod fmod_vc HINTS "${FMOD_ROOT}" ENV FMOD_ROOT
  PATH_SUFFIXES api/core/lib/x86_64 api/core/lib/x64)

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(FMOD REQUIRED_VARS FMOD_LIBRARY FMOD_INCLUDE_DIR)

if(FMOD_FOUND AND NOT TARGET FMOD::Core)
  add_library(FMOD::Core UNKNOWN IMPORTED)
  set_target_properties(FMOD::Core PROPERTIES
    IMPORTED_LOCATION "${FMOD_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${FMOD_INCLUDE_DIR}")
endif()
