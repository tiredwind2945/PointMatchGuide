# =====================================================================
# MMS Server Qt 封装层（simu61850 移植，原工程编译为 IECmmssrv）
#
# 依赖：../mmslite（SISCO 协议栈）、../mmssrc（C 桥接）、../tool（工具头）
# =====================================================================
cmake_minimum_required(VERSION 3.14)
project(iec_mmssrv LANGUAGES CXX C)

set(MMSSRV_ROOT ${CMAKE_CURRENT_SOURCE_DIR})
set(MMSLITE_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../mmslite)

find_package(Qt5 REQUIRED COMPONENTS Core Widgets Network)

add_library(iec_mmssrv STATIC
    ${MMSSRV_ROOT}/../mmssrc/event.c
    ${MMSSRV_ROOT}/../mmssrc/mvl_acse.c
    ${MMSSRV_ROOT}/../mmssrc/mmsop_en.c
    ${MMSSRV_ROOT}/../mmssrc/reject.c
    ${MMSSRV_ROOT}/../mmssrc/mvlop_en.c
    ${MMSSRV_ROOT}/../mmssrc/mvl_usr.cpp
    ${MMSSRV_ROOT}/../mmssrc/mmseventthread.cpp
    ${MMSSRV_ROOT}/mvl_server.cpp
    ${MMSSRV_ROOT}/mmsserver.cpp
    ${MMSSRV_ROOT}/mmsdata.cpp
    ${MMSSRV_ROOT}/mmsdataset.cpp
    ${MMSSRV_ROOT}/../mmssrc/mmshandler.cpp
    ${MMSSRV_ROOT}/mmssrvdata.cpp
)

target_include_directories(iec_mmssrv PUBLIC
    ${MMSSRV_ROOT}
    ${MMSSRV_ROOT}/../mmssrc
    ${MMSSRV_ROOT}/../tool
    ${MMSSRV_ROOT}/../inc
    ${MMSLITE_ROOT}/inc
)

# 原 mmssrv.pro 编译宏：MMSSRV_DLL 为功能开关（InitServer/Init 等实现体），
# 静态库下 __declspec(dllexport) 会被忽略，保留宏以启用完整功能。
target_compile_definitions(iec_mmssrv PRIVATE
    MMSSRV_DLL
    DEBUG_SISCO
    MMS_LITE
    ETHERNET
    MOSI
    LEAN_T
    S_MT_SUPPORT
)

if(MSVC)
    target_compile_definitions(iec_mmssrv PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
    target_compile_options(iec_mmssrv PRIVATE /W1)
endif()

target_link_libraries(iec_mmssrv PUBLIC Qt5::Core Qt5::Widgets Qt5::Network mmslite)
