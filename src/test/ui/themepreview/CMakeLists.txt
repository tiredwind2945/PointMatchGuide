cmake_minimum_required(VERSION 3.16)
# 可独立构建的主题测试，不配置或链接主程序及协议依赖。
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(ThemePreviewTests LANGUAGES CXX)
    enable_testing()
    find_package(Qt5 5.15 REQUIRED COMPONENTS Widgets Test)
endif()
get_filename_component(PMG_THEME_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
if(NOT TARGET PowerComm::EquipmentIcons)
    get_filename_component(POWERCOMM_PLATFORM_SOURCE_DIR
        "${PMG_THEME_SOURCE}/../../powercomm-platform" ABSOLUTE)
    if(NOT EXISTS "${POWERCOMM_PLATFORM_SOURCE_DIR}/CMakeLists.txt")
        message(FATAL_ERROR "PowerCommPlatform source not found: ${POWERCOMM_PLATFORM_SOURCE_DIR}")
    endif()
    set(POWERCOMM_PLATFORM_BUILD_CRYPTO OFF CACHE BOOL "Unused by theme preview" FORCE)
    set(POWERCOMM_PLATFORM_BUILD_LICENSE OFF CACHE BOOL "Unused by theme preview" FORCE)
    set(POWERCOMM_PLATFORM_BUILD_QRTRANSFER OFF CACHE BOOL "Unused by theme preview" FORCE)
    set(POWERCOMM_PLATFORM_BUILD_UPDATER OFF CACHE BOOL "Unused by theme preview" FORCE)
    set(POWERCOMM_PLATFORM_BUILD_EQUIPMENTICONS ON CACHE BOOL "Equipment icon resources" FORCE)
    set(POWERCOMM_PLATFORM_BUILD_TESTS OFF CACHE BOOL "Tests managed by consumer" FORCE)
    set(POWERCOMM_PLATFORM_BUILD_EXAMPLES OFF CACHE BOOL "No platform examples" FORCE)
    set(POWERCOMM_PLATFORM_QT_MAJOR 5 CACHE STRING "Match product Qt" FORCE)
    add_subdirectory("${POWERCOMM_PLATFORM_SOURCE_DIR}"
        "${CMAKE_CURRENT_BINARY_DIR}/powercomm-platform" EXCLUDE_FROM_ALL)
endif()
add_executable(pmg_themepreview_test
    themepreviewtest.cpp
    themepreviewtest.h
    ${PMG_THEME_SOURCE}/ui/theme/apptheme.cpp
    ${PMG_THEME_SOURCE}/ui/theme/thememanager.cpp
    ${PMG_THEME_SOURCE}/ui/theme/themestyle.cpp
    ${PMG_THEME_SOURCE}/ui/widgets/themepreviewbutton.cpp
    ${PMG_THEME_SOURCE}/ui/widgets/themepreviewbutton.h
    ${PMG_THEME_SOURCE}/pointmatchguide.qrc)
target_include_directories(pmg_themepreview_test PRIVATE ${PMG_THEME_SOURCE})
target_link_libraries(pmg_themepreview_test PRIVATE
    Qt5::Widgets Qt5::Test PowerComm::EquipmentIcons)
target_compile_features(pmg_themepreview_test PRIVATE cxx_std_17)
target_compile_definitions(pmg_themepreview_test PRIVATE PMG_THEME_SOURCE_DIR="${PMG_THEME_SOURCE}")
if(MSVC)
    target_compile_options(pmg_themepreview_test PRIVATE /utf-8)
endif()
set_target_properties(pmg_themepreview_test PROPERTIES AUTOMOC ON AUTORCC ON)
add_test(NAME themepreview COMMAND pmg_themepreview_test)
if(WIN32)
    get_filename_component(PMG_THEME_QT_ROOT "${Qt5_DIR}/../../.." ABSOLUTE)
    set_tests_properties(themepreview PROPERTIES TIMEOUT 30 LABELS "ui;smoke" ENVIRONMENT
        "QT_QPA_PLATFORM=offscreen;QT_QPA_PLATFORM_PLUGIN_PATH=${PMG_THEME_QT_ROOT}/plugins/platforms")
else()
    set_tests_properties(themepreview PROPERTIES TIMEOUT 30 LABELS "ui;smoke"
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
