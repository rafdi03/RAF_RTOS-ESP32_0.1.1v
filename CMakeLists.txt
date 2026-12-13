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
    raf_com
)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
idf_build_set_property(MINIMAL_BUILD ON)
project(raf-framework)