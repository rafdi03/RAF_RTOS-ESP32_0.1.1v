# The following lines of boilerplate have to be in your project's
# CMakeLists in this exact order for cmake to work correctly
cmake_minimum_required(VERSION 3.22)

# ============================================================
# RAF Framework — Component Whitelist
# ------------------------------------------------------------
# Hanya component ini yang dibuild.
# raf_com (baru) = skeleton Fase 1: init/validasi config + status.
# Kode lama dipindah ke legacy/raf_com_legacy (tidak dibuild).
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

# Di Windows, beberapa instalasi git (mis. paket scoop minimal) tidak punya
# `git submodule`. IDF memanggilnya saat configure dan mencetak error palsu.
# Jika GIT_EXECUTABLE belum diset, arahkan ke Git for Windows standar.
if(WIN32 AND NOT DEFINED GIT_EXECUTABLE)
    foreach(_raf_git "C:/Program Files/Git/cmd/git.exe" "C:/Program Files/Git/bin/git.exe")
        if(EXISTS "${_raf_git}")
            set(GIT_EXECUTABLE "${_raf_git}" CACHE FILEPATH "Git executable")
            break()
        endif()
    endforeach()
endif()

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
# CATATAN: jangan set MINIMAL_BUILD saat COMPONENTS sudah didefinisikan.
# IDF akan mengabaikannya dan mencetak warning.
project(raf-framework)