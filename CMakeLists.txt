cmake_minimum_required(VERSION 3.24)
project(MFoMTRecomp VERSION 0.0.1 LANGUAGES C CXX)
set(GBARECOMP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/gbarecomp" CACHE PATH "Motor")
set(GBARECOMP_ENABLE_HQ2X OFF CACHE BOOL "" FORCE)
include("${GBARECOMP_ROOT}/cmake/GbaGame.cmake")
gbarecomp_add_game(MFoMTRecomp
    CONFIG game.toml
    CONFIG_OVERLAYS symbols/seeds.toml
    WINDOW_TITLE "MFoMT Recomp"
    SOURCES src/main.cpp src/game.cpp src/view.cpp src/gameplay.cpp src/controls.cpp src/pixels.cpp src/portraits.cpp src/hd2d.cpp src/legend.cpp)
target_include_directories(MFoMTRecomp PRIVATE recomp-ui/src recomp-ui/src/common)
find_package(ZLIB REQUIRED)
target_link_libraries(MFoMTRecomp PRIVATE ZLIB::ZLIB)
target_include_directories(MFoMTRecomp_launcher PRIVATE src)
if(GBARECOMP_STATIC_RELEASE AND TARGET SDL2::SDL2-static)
    target_link_libraries(MFoMTRecomp PRIVATE SDL2::SDL2-static)
else()
    target_link_libraries(MFoMTRecomp PRIVATE SDL2::SDL2)
endif()
