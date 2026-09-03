cmake_minimum_required(VERSION 3.16)
# 可独立构建的主题测试，不配置或链接主程序及协议依赖。
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(ThemePreviewTests LANGUAGES CXX)
    enable_testing()
    find_package(Qt5 5.15 REQUIRED COMPONENTS Widgets Test)
endif()
get_filename_component(PMG_THEME_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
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
target_link_libraries(pmg_themepreview_test PRIVATE Qt5::Widgets Qt5::Test)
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
