# 与直接依赖 PowerCommCore 的最低版本保持一致，避免配置到子工程时才失败。
cmake_minimum_required(VERSION 3.22)
project(PointMatchGuide
    VERSION 1.2.0
    LANGUAGES CXX
)

# Retired build caches must not silently select another application entry.
if(POINTMATCH_USE_LEGACY_WIDGETS)
    message(FATAL_ERROR "Qt 5/Widgets has been removed. Configure a fresh Qt 6.8+ build directory.")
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
#   .build  —— 编译中间文件（CMakeFiles/obj/build.ninja 等）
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
# 让 moc 能找到当前目录头文件。
set(CMAKE_INCLUDE_CURRENT_DIR ON)
set(CMAKE_AUTOUIC OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

# Qt 6/QML is the only application entry.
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
