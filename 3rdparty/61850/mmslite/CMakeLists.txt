# =====================================================================
# SISCO MMSLite 静态库构建（CMake/MSVC 集成）
#
# 来源：3rdparty/61850/mmslite（SISCO MMSEASE-LITE 商用协议栈，2002-2005）
# 构建划分与编译宏严格对应原工程 mk/unix/*/*.pro（qmake/MinGW 版），
# 源文件清单由 cmake/mmslite_sources.cmake 提供（脚本从 .pro 提取）。
#
# 本目录为纯 C/C++ 协议栈，不依赖 Qt，符合"协议层不依赖 Qt Widget"原则。
# =====================================================================
cmake_minimum_required(VERSION 3.14)
project(mmslite LANGUAGES C CXX)

include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/mmslite_sources.cmake)

set(MMSLITE_INC ${CMAKE_CURRENT_SOURCE_DIR}/inc)

# 公共宏：原工程各 .pro 均带 MMS_LITE / DEBUG_SISCO
set(MMSLITE_COMMON_DEFS MMS_LITE DEBUG_SISCO)
if(MSVC)
    list(APPEND MMSLITE_COMMON_DEFS _CRT_SECURE_NO_WARNINGS NOMINMAX)
endif()

function(mmslite_add_static_lib name)
    cmake_parse_arguments(ARG "" "" "DEFINES;SOURCES" ${ARGN})
    add_library(${name} STATIC ${ARG_SOURCES})
    target_include_directories(${name} PUBLIC ${MMSLITE_INC})
    target_compile_definitions(${name} PRIVATE ${MMSLITE_COMMON_DEFS} ${ARG_DEFINES})
    if(MSVC)
        # 2002-2005 年代的 C 代码告警量巨大且无实际价值，降到 W1 保持日志可读
        target_compile_options(${name} PRIVATE /W1)
    endif()
endfunction()

# util_ld 平台分支：win32 用 glbsem_w32.c + msjexhnd.cpp，unix 用 glbsem_unix.c
set(UTIL_SRCS ${UTIL_LD_SOURCES})
if(WIN32)
    list(REMOVE_ITEM UTIL_SRCS src/glbsem_unix.c)
else()
    list(REMOVE_ITEM UTIL_SRCS src/glbsem_w32.c src/msjexhnd.cpp)
endif()

mmslite_add_static_lib(mmslite_asn1   SOURCES ${ASN1_LD_SOURCES})
mmslite_add_static_lib(mmslite_mem    SOURCES ${MEM_LD_SOURCES})
mmslite_add_static_lib(mmslite_slog   SOURCES ${SLOG_LD_SOURCES})
mmslite_add_static_lib(mmslite_util   SOURCES ${UTIL_SRCS} DEFINES S_MT_SUPPORT)
mmslite_add_static_lib(mmslite_mmsl   SOURCES ${MMSL_LD_SOURCES})
mmslite_add_static_lib(mmslite_mmsle  SOURCES ${MMSLE_LD_SOURCES})
mmslite_add_static_lib(mmslite_mvl    SOURCES ${MVL_LD_SOURCES})
# 用户层回调（mvl_ind_rcvd/mvl_conf_rcvd/u_mvl_reject_ind/_mvl_tmpnam 等）由
# mvls 库自身的 mvl_serv 引用，同库提供可避免静态库链接顺序导致的未定义符号
# （Windows 的 link.exe 会回扫库，Linux 的 GNU ld 不会，故统一并入本库）。
mmslite_add_static_lib(mmslite_mvls SOURCES ${MVLS_LD_SOURCES} mvl/src/mvlop_en.c mvl/usr/reject.c
                       DEFINES USE_MANUFACTURED_OBJS)
# mvlop_en.c 需服务器版 mmsop_en.h（../mmssrv），其余源文件保持 mmslite/inc 路径
set_source_files_properties(mvl/src/mvlop_en.c PROPERTIES
    INCLUDE_DIRECTORIES ${CMAKE_CURRENT_SOURCE_DIR}/../mmssrv)
mmslite_add_static_lib(mmslite_ositcps SOURCES ${OSITCPS_LD_SOURCES}
                       DEFINES LEAN_T MOSI TP0_ENABLED GENSOCK_THREAD_SUPPORT S_MT_SUPPORT)
mmslite_add_static_lib(mmslite_ssec0  SOURCES ${SSEC0_LD_SOURCES})

if(WIN32)
    # msjexhnd.cpp 面向 Unicode 编写（wcscpy/wcsrchr/L""），必须同时定义
    # UNICODE 与 _UNICODE，否则 TCHAR 退化为 char 导致类型不匹配。
    target_compile_definitions(mmslite_util PRIVATE UNICODE _UNICODE)
endif()

# 对外聚合接口：链接顺序与原工程 mmssrv.pro 一致（mvls 在前）
add_library(mmslite INTERFACE)
target_link_libraries(mmslite INTERFACE
    mmslite_mvls
    mmslite_mmsle
    mmslite_mmsl
    mmslite_ositcps
    mmslite_slog
    mmslite_ssec0
    mmslite_asn1
    mmslite_util
    mmslite_mem
)
if(WIN32)
    target_link_libraries(mmslite INTERFACE ws2_32 winmm)
endif()
