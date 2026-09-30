# 与直接依赖 PowerCommCore 的最低版本保持一致，避免配置到子工程时才失败。
cmake_minimum_required(VERSION 3.22)
project(PointMatchGuide
    VERSION 1.2.0
    LANGUAGES CXX
)

# Qt 6/QML is the default application. Use a separate build directory for Widgets.
option(POINTMATCH_USE_LEGACY_WIDGETS "Build the legacy Qt 5 Widgets application" OFF)
if(DEFINED POINTMATCH_BUILD_QML_SHELL)
    message(DEPRECATION "POINTMATCH_BUILD_QML_SHELL is obsolete. Qt 6/QML is now the default; use POINTMATCH_USE_LEGACY_WIDGETS=ON for Qt 5.")
endif()

# Unix Makefiles、Ninja 等单配置生成器未指定构建类型时默认使用 Release。
# 用户显式传入 Debug、RelWithDebInfo 或 MinSizeRel 时保留其选择；多配置生成器由构建阶段选择配置。
if(NOT CMAKE_CONFIGURATION_TYPES AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "构建类型" FORCE)
    set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS
        Debug Release RelWithDebInfo MinSizeRel)
endif()

# 日常只构建主程序及其依赖；测试、诊断程序和编译回归需显式开启。
option(BUILD_TESTING "构建 PointMatchGuide 测试和诊断程序" OFF)
option(POINTMATCH_ENABLE_TEST_SECURITY "启用测试验收所需的登录、角色权限和密码复核" OFF)
if(BUILD_TESTING)
    enable_testing()
endif()

# 构建布局：
#   .build  —— 编译中间文件（CMakeFiles/obj/build.ninja 等，见 CMakePresets.json binaryDir）
#   install —— 程序/Windows DLL → install/bin，Linux 共享库 → install/lib，
#              静态库 → install/lib/<config>；Debug 程序及共享库使用 debug 子目录。
# 可用 -DDEP_ROOT=... 覆盖 install 位置。
set(DEP_ROOT "${PROJECT_SOURCE_DIR}/../install" CACHE PATH "依赖与产物输出根目录")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${DEP_ROOT}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${DEP_ROOT}/bin)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${DEP_ROOT}/lib/debug)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${DEP_ROOT}/bin/debug)
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${DEP_ROOT}/bin/debug)
else()
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${DEP_ROOT}/lib/release)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${DEP_ROOT}/lib")
    if(CMAKE_BUILD_TYPE STREQUAL "Debug")
        set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${DEP_ROOT}/lib/debug")
    endif()
    # 保留 CMake 自动生成的构建 RPATH，使程序可找到独立目录中的共享库。
endif()

# 设置 C++ 标准。
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 移植层（SISCO 协议栈）大量使用 #if defined(linux) 判断平台；
# 开启 C++ 扩展（gnu++17）会连带引入该宏，此处手动补充以兼容严格标准编译。
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_compile_definitions(linux)
endif()

# MSVC 下将源文件编码统一为 UTF-8（解决中文注释/字符串乱码）。
if(MSVC)
    add_compile_options("/utf-8")
endif()

# 导出编译数据库，供 clangd、AI 和静态分析工具使用。
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
# 让 moc/uic 能找到当前目录头文件。
set(CMAKE_INCLUDE_CURRENT_DIR ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

# .ui 按 app、dialogs、pages 和共享业务组件分层；只有 App 组装适配器
# include "ui_mainwindow.h"。AutoUic 仍需在各表单目录查找生成输入。
set(CMAKE_AUTOUIC_SEARCH_PATHS
    ${CMAKE_CURRENT_SOURCE_DIR}/ui
    ${CMAKE_CURRENT_SOURCE_DIR}/app
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/dialogs
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/components/network
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/pages/import
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/pages/validation
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/pages/network
    ${CMAKE_CURRENT_SOURCE_DIR}/pointmatch/common/ui
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/launcher
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/filediff
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/filetransfer/ui
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/networktool/ui
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/iec104client
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/iec104server
)

# Keep the product target and output path stable when switching the UI entry.
if(NOT POINTMATCH_USE_LEGACY_WIDGETS)
    find_package(Qt6 6.8 REQUIRED COMPONENTS Quick QuickControls2 QuickDialogs2 Svg Sql Concurrent)
    include(cmake/qml.cmake)
    add_executable(pointmatchguide WIN32)
    target_sources(pointmatchguide PRIVATE ${PMG_QML_APPLICATION_SOURCES})
    target_compile_definitions(pointmatchguide PRIVATE PMG_PRODUCT_VERSION=\"${PROJECT_VERSION}\")
    pmg_add_qml_workflow(pointmatchguide)
    install(TARGETS pointmatchguide RUNTIME DESTINATION bin)
    if(BUILD_TESTING)
        find_package(Qt6 6.8 REQUIRED COMPONENTS Test)
        set(PMG_SOURCE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
        include(test/cmake/qmltests.cmake)
    endif()
    return()
endif()

# 查找 Qt5 模块：不再硬编码路径。
# 优先级：-DQt5_DIR / -DCMAKE_PREFIX_PATH > 平台已知安装位置回退。
if(NOT Qt5_DIR AND NOT CMAKE_PREFIX_PATH)
    if(WIN32)
        foreach(_qt_hint
                "C:/Qt/5.15.2/msvc2019_64/lib/cmake/Qt5"
                "C:/Qt/5.15.2/mingw81_64/lib/cmake/Qt5")
            if(EXISTS "${_qt_hint}")
                set(Qt5_DIR "${_qt_hint}")
                break()
            endif()
        endforeach()
    else()
        # 麒麟/Ubuntu 部署机 Qt 安装位置。
        if(EXISTS "/usr/wiscom/tools/Qt5.15.2/5.15.2/gcc_64/lib/cmake/Qt5")
            set(Qt5_DIR "/usr/wiscom/tools/Qt5.15.2/5.15.2/gcc_64/lib/cmake/Qt5")
        endif()
    endif()
endif()
find_package(Qt5 REQUIRED COMPONENTS
    Widgets
    Xml
    Network
    WebSockets
    Concurrent
    Sql
    Svg
    # SerialPort    # IEC103 串口模块暂未启用，待需要时取消注释。
)
# 主程序不依赖 Qt Test，只有启用测试时才要求安装该模块。
if(BUILD_TESTING)
    find_package(Qt5 REQUIRED COMPONENTS Test)
endif()

# std::thread 的系统依赖必须显式声明，不能依赖 Qt 或协议库间接带入 pthread。
set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)

# PowerCommFramework 统一承载 Core 与 Foundation；两个组件仍按各自边界独立接入。
# 框架仓库现名 PowerCommFramework，更名前的检出仍使用 powercommfoundation，
# 因此按同级目录探测两种命名；显式传入 -DPOWERCOMM_FRAMEWORK_SOURCE_DIR=... 时优先采用。
set(_pmg_framework_dir_hints
    "${PROJECT_SOURCE_DIR}/../../powercommframework"
    "${PROJECT_SOURCE_DIR}/../../powercommfoundation")
set(_pmg_default_powercomm_framework_dir "${PROJECT_SOURCE_DIR}/../../powercommframework")
foreach(_pmg_framework_dir_hint IN LISTS _pmg_framework_dir_hints)
    if(EXISTS "${_pmg_framework_dir_hint}/CMakeLists.txt")
        set(_pmg_default_powercomm_framework_dir "${_pmg_framework_dir_hint}")
        break()
    endif()
endforeach()
unset(_pmg_framework_dir_hint)
unset(_pmg_framework_dir_hints)
# 已有构建目录若缓存的是更名前的同级路径，则在重新配置时自动切换到探测到的目录；
# 显式配置且仍然存在的自定义路径继续保留。
if(DEFINED POWERCOMM_FRAMEWORK_SOURCE_DIR
        AND NOT EXISTS "${POWERCOMM_FRAMEWORK_SOURCE_DIR}"
        AND EXISTS "${_pmg_default_powercomm_framework_dir}/CMakeLists.txt")
    set(POWERCOMM_FRAMEWORK_SOURCE_DIR "${_pmg_default_powercomm_framework_dir}" CACHE PATH
        "PowerCommFramework 源码根目录" FORCE)
else()
    set(POWERCOMM_FRAMEWORK_SOURCE_DIR "${_pmg_default_powercomm_framework_dir}" CACHE PATH
        "PowerCommFramework 源码根目录")
endif()
unset(_pmg_default_powercomm_framework_dir)
include(cmake/supportdependencies.cmake)

# 公共通信核心只维护于 PowerCommFramework/core。保留既有变量名供调用方覆盖路径；
# 已有构建目录若缓存的是迁移前默认值，则在重新配置时自动切换到新目录。
set(_pmg_legacy_powercommcore_source_dir "${PROJECT_SOURCE_DIR}/../../powercommcore")
set(_pmg_default_powercommcore_source_dir "${POWERCOMM_FRAMEWORK_SOURCE_DIR}/core")
if(DEFINED POWERCOMMCORE_SOURCE_DIR
        AND POWERCOMMCORE_SOURCE_DIR STREQUAL _pmg_legacy_powercommcore_source_dir)
    set(POWERCOMMCORE_SOURCE_DIR "${_pmg_default_powercommcore_source_dir}" CACHE PATH
        "PowerCommCore 源码根目录" FORCE)
else()
    set(POWERCOMMCORE_SOURCE_DIR "${_pmg_default_powercommcore_source_dir}" CACHE PATH
        "PowerCommCore 源码根目录")
endif()
unset(_pmg_legacy_powercommcore_source_dir)
unset(_pmg_default_powercommcore_source_dir)
if(NOT EXISTS "${POWERCOMMCORE_SOURCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "未找到 PowerCommCore：${POWERCOMMCORE_SOURCE_DIR}")
endif()
set(POWERCOMM_BUILD_PROFILE QT5_LEGACY CACHE STRING
    "pointmatchguide 固定使用 Qt 5 与 Legacy IEC 61850 后端" FORCE)
set(POWERCOMM_BUILD_IEC103 OFF CACHE BOOL "pointmatchguide 暂不启用 IEC103" FORCE)
set(POWERCOMM_BUILD_FILETRANSFER ON CACHE BOOL
    "pointmatchguide 使用 PowerCommCore 文件传输协议门面" FORCE)
set(POWERCOMM_BUILD_DATA ON CACHE BOOL "pointmatchguide 使用 PowerCommCore 工程数据模块" FORCE)
set(POWERCOMM_BUILD_TIMESYNC ON CACHE BOOL "pointmatchguide 使用 PowerCommCore SNTP 对时模块" FORCE)
set(POWERCOMM_QXLSX_SOURCE_DIR "${PROJECT_SOURCE_DIR}/../3rdparty/QXlsx" CACHE PATH
    "PowerCommCore 主站点表解析使用的 QXlsx 源码" FORCE)
set(POWERCOMM_BUILD_XLSX ON CACHE BOOL "pointmatchguide 使用 PowerCommCore 主站点表解析" FORCE)
set(POWERCOMM_BUILD_TESTS OFF CACHE BOOL "由上层项目管理测试" FORCE)
add_subdirectory("${POWERCOMMCORE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/powercommcore")

# PowerCommCore 的 lib60870 同时创建静态库 lib60870 和共享库 lib60870-shared。
# MSVC 共享库的导入库默认也叫 lib60870.lib，会与静态库在 install/lib/release 冲突。
# 当前产品只链接静态库，因此将共享库导入库单独放到 install/lib/import；DLL 仍输出到 install/bin。
if(TARGET lib60870-shared)
    set_target_properties(lib60870-shared PROPERTIES
        ARCHIVE_OUTPUT_DIRECTORY "${DEP_ROOT}/lib/import"
        ARCHIVE_OUTPUT_DIRECTORY_RELEASE "${DEP_ROOT}/lib/import"
    )
endif()

# 主目标只负责组装；各模块在 cmake/<module>.cmake 中维护自己的源码清单。
add_executable(pointmatchguide WIN32)
target_compile_definitions(pointmatchguide PRIVATE
    POINTMATCH_ENABLE_TEST_SECURITY=$<BOOL:${POINTMATCH_ENABLE_TEST_SECURITY}>
    PMG_PRODUCT_VERSION=\"${PROJECT_VERSION}\")
include("${CMAKE_CURRENT_LIST_DIR}/cmake/app.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/cmake/logging.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/cmake/pointmatch.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/cmake/projectdata.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/cmake/store.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/cmake/report.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/cmake/simulation.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/cmake/platform.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/cmake/ui.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/cmake/tools.cmake")

target_include_directories(pointmatchguide
    PRIVATE
        ${PROJECT_SOURCE_DIR}
        ${PROJECT_SOURCE_DIR}/app
        ${PROJECT_SOURCE_DIR}/ui/controllers
        ${PROJECT_SOURCE_DIR}/ui/dialogs
        ${PROJECT_SOURCE_DIR}/store
        ${PROJECT_SOURCE_DIR}/ui/widgets
        ${PROJECT_SOURCE_DIR}/ui/widgets/modeslideshow
        ${PROJECT_SOURCE_DIR}/ui/models
        ${PROJECT_SOURCE_DIR}/tools/filetransfer/core
        ${PROJECT_SOURCE_DIR}/tools/filetransfer/ui
        ${PROJECT_SOURCE_DIR}/tools/networktool/core
        ${PROJECT_SOURCE_DIR}/tools/networktool/ui
        ${PROJECT_SOURCE_DIR}/platform/network
        ${PROJECT_SOURCE_DIR}/platform/timesync
        ${PROJECT_SOURCE_DIR}/ui/helpers
        ${PROJECT_SOURCE_DIR}/pointmatch/common/core
        ${PROJECT_SOURCE_DIR}/pointmatch/common/ui
        ${PROJECT_SOURCE_DIR}/pointmatch/stationremotecheck/core
        ${PROJECT_SOURCE_DIR}/pointmatch/stationremotecheck/store
        ${PROJECT_SOURCE_DIR}/pointmatch/stationremotecheck/ui
        ${PROJECT_SOURCE_DIR}/pointmatch/masterstationsimulation/ui
        ${PROJECT_SOURCE_DIR}/pointmatch/masterstationpointmatch/core
        ${PROJECT_SOURCE_DIR}/pointmatch/masterstationpointmatch/store
        ${PROJECT_SOURCE_DIR}/pointmatch/masterstationpointmatch/ui
        ${PROJECT_SOURCE_DIR}/pointmatch/sequenceforwarding/core
        ${PROJECT_SOURCE_DIR}/pointmatch/sequenceforwarding/store
        ${PROJECT_SOURCE_DIR}/pointmatch/sequenceforwarding/ui
)

# 外部共享头文件目录（部署环境存在时使用，可 -DEXT_INC_DIR=... 覆盖）。
set(EXT_INC_DIR "${PROJECT_SOURCE_DIR}/../../../inc" CACHE PATH "外部共享头文件目录（可选）")
if(EXISTS "${EXT_INC_DIR}")
    target_include_directories(pointmatchguide PRIVATE ${EXT_INC_DIR})
endif()

target_link_libraries(pointmatchguide
    PRIVATE
        Qt5::Widgets
        Qt5::Xml
        Qt5::Network
        Qt5::WebSockets
        Qt5::Concurrent
        Qt5::Sql
        Qt5::Svg
        Threads::Threads
        PowerComm::IEC104
        PowerComm::IEC61850
        PowerComm::FileTransfer
        PowerComm::TimeSync
        PowerComm::Data
        PowerComm::PlatformHelpers
        PowerComm::QrTransfer
        PowerComm::EquipmentIcons
        PowerComm::Logging
        ZXing::ZXing
        Qt5::GuiPrivate
        # Qt5::SerialPort   # IEC103 串口模块暂未启用。
)
if(WIN32)
    # QXlsx 由 add_subdirectory 提供；网络枚举（GetAdaptersAddresses）
    # 与 UAC 提权（ShellExecuteW）、自定义窗口 DWM 外观需要系统库。
    target_link_libraries(pointmatchguide PRIVATE
        QXlsx::QXlsx ws2_32 iphlpapi shell32 advapi32 psapi dwmapi)
else()
    # QXlsx 与 Windows 一致，由 3rdparty/QXlsx 源码 add_subdirectory 提供。
    target_link_libraries(pointmatchguide PRIVATE QXlsx::QXlsx)
endif()

# 测试与诊断程序仅在显式开启时加入构建，避免日常重复编译产品源码。
if(BUILD_TESTING)
    # 独立表单/样式回归，不启动主程序或协议服务。
    add_subdirectory(test/ui/uistyle)
    include(test/tests.cmake)
endif()
