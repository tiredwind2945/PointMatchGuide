# =====================================================================
# IEC 61850 服务器核心层（simu61850 移植，原工程编译为 IEC61850srv）
#
# 依赖：../mmssrv（MMS 封装）、../tool（工具头）、../mmslite（协议栈）
# 提供：P6 数据模型、LoadSCD/LoadCID、RCB 报告、遥控（SBO）、定值、日志
# =====================================================================
cmake_minimum_required(VERSION 3.14)
project(iec61850srv LANGUAGES CXX)

set(P61850_ROOT ${CMAKE_CURRENT_SOURCE_DIR})
set(MMSSRV_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../mmssrv)
set(MMSLITE_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../mmslite)

find_package(Qt5 REQUIRED COMPONENTS Core Xml Network)

add_library(iec61850srv STATIC
    p61850server.cpp
    p6ied.cpp
    p6ld.cpp
    p6ln.cpp
    p6data.cpp
    p6model.cpp
    p6fc.cpp
    p6dataset.cpp
    reporthandler.cpp
    p6datahandler.cpp
    p61850handler.cpp
    controlhandler.cpp
    loghandler.cpp
    logthread.cpp
    settinghandler.cpp
    subscribehandler.cpp
)

target_include_directories(iec61850srv PUBLIC
    ${P61850_ROOT}
    ${MMSSRV_ROOT}
    ${CMAKE_CURRENT_SOURCE_DIR}/../tool
    ${CMAKE_CURRENT_SOURCE_DIR}/../inc
    ${MMSLITE_ROOT}/inc
)

target_compile_definitions(iec61850srv PRIVATE P61850SRV_DLL)

if(MSVC)
    target_compile_definitions(iec61850srv PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
    target_compile_options(iec61850srv PRIVATE /W1)
endif()

target_link_libraries(iec61850srv PUBLIC Qt5::Core Qt5::Xml Qt5::Network iec_mmssrv)
