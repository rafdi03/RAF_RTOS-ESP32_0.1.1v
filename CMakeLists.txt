# The following lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.22)

# ============================================================
# RAF Framework - Component Whitelist
# ------------------------------------------------------------
# Only these components are built.
# raf_com (new) = Phase 1 skeleton: config init/validation + status.
# Legacy code was moved to legacy/raf_com_legacy (not built).
# ============================================================
set(COMPONENTS
    main
    raf_core
    raf_app
    raf_utils
    raf_hal
    raf_logger
    raf_ble
    raf_ota
    raf_com
    raf_modules
)

# On Windows, some git installations (e.g., minimal scoop packages) lack
# `git submodule`. IDF invokes it during configure and prints a spurious error.
# If GIT_EXECUTABLE is not set yet, point it to standard Git for Windows.
if(WIN32 AND NOT DEFINED GIT_EXECUTABLE)
    foreach(_raf_git "C:/Program Files/Git/cmd/git.exe" "C:/Program Files/Git/bin/git.exe")
        if(EXISTS "${_raf_git}")
            set(GIT_EXECUTABLE "${_raf_git}" CACHE FILEPATH "Git executable")
            break()
        endif()
    endforeach()
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# NOTE: do not set MINIMAL_BUILD when COMPONENTS is already defined.
# IDF will ignore it and print a warning.
project(raf-framework)