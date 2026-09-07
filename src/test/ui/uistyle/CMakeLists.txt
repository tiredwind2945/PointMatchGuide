cmake_minimum_required(VERSION 3.16)
# Independent Qt form tests: do not configure the product or protocol libraries.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(UiStyleTests LANGUAGES CXX)
    enable_testing()
    find_package(Qt5 5.15 REQUIRED COMPONENTS Widgets Test Svg Network)
endif()
get_filename_component(PMG_STYLE_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
add_executable(pmg_uistyle_test
    uistyletest.cpp uistyletest.h
    ${PMG_STYLE_SOURCE}/ui/widgets/windowchrome.cpp
    ${PMG_STYLE_SOURCE}/ui/widgets/windowchrome.h
    ${PMG_STYLE_SOURCE}/ui/theme/apptheme.cpp
    ${PMG_STYLE_SOURCE}/ui/theme/themedicon.cpp
    ${PMG_STYLE_SOURCE}/ui/theme/themedicon.h
    ${PMG_STYLE_SOURCE}/ui/theme/thememanager.cpp
    ${PMG_STYLE_SOURCE}/ui/theme/themestyle.cpp
    ${PMG_STYLE_SOURCE}/app/mainwindow.ui
    ${PMG_STYLE_SOURCE}/ui/dialogs/projectmanagerdialog.ui
    ${PMG_STYLE_SOURCE}/ui/dialogs/projecteditdialog.ui
    ${PMG_STYLE_SOURCE}/ui/dialogs/logindialog.ui
    ${PMG_STYLE_SOURCE}/ui/dialogs/usermanagerdialog.ui
    ${PMG_STYLE_SOURCE}/ui/pages/import/importpagewidget.cpp
    ${PMG_STYLE_SOURCE}/ui/pages/import/importpagewidget.h
    ${PMG_STYLE_SOURCE}/ui/pages/import/importpagewidget.ui
    ${PMG_STYLE_SOURCE}/ui/pages/import/importfilerow.cpp
    ${PMG_STYLE_SOURCE}/ui/pages/import/importfilerow.h
    ${PMG_STYLE_SOURCE}/ui/pages/import/importfilerow.ui
    ${PMG_STYLE_SOURCE}/ui/pages/import/importfilestatus.cpp
    ${PMG_STYLE_SOURCE}/ui/widgets/stepbar.cpp
    ${PMG_STYLE_SOURCE}/ui/widgets/stepbar.h
    ${PMG_STYLE_SOURCE}/ui/widgets/wrappinglabel.cpp
    ${PMG_STYLE_SOURCE}/ui/widgets/wrappinglabel.h
    ${PMG_STYLE_SOURCE}/ui/widgets/themepreviewbutton.cpp
    ${PMG_STYLE_SOURCE}/ui/widgets/themepreviewbutton.h
    ${PMG_STYLE_SOURCE}/ui/widgets/communicationeventwidget.cpp
    ${PMG_STYLE_SOURCE}/ui/widgets/communicationeventwidget.h
    ${PMG_STYLE_SOURCE}/ui/widgets/framepreviewbuffer.cpp
    ${PMG_STYLE_SOURCE}/ui/widgets/framepreviewbuffer.h
    ${PMG_STYLE_SOURCE}/ui/widgets/framepreviewwidget.cpp
    ${PMG_STYLE_SOURCE}/ui/widgets/framepreviewwidget.h
    ${PMG_STYLE_SOURCE}/ui/components/network/iec61850networkconfigwidget.cpp
    ${PMG_STYLE_SOURCE}/ui/components/network/iec61850networkconfigwidget.h
    ${PMG_STYLE_SOURCE}/ui/components/network/iec61850networkconfigwidget.ui
    ${PMG_STYLE_SOURCE}/ui/pages/network/iec61850receiverconfigwidget.cpp
    ${PMG_STYLE_SOURCE}/ui/pages/network/iec61850receiverconfigwidget.h
    ${PMG_STYLE_SOURCE}/ui/pages/network/iec61850receiverconfigwidget.ui
    ${PMG_STYLE_SOURCE}/platform/network/common/iec61850receiverconfig.cpp
    ${PMG_STYLE_SOURCE}/platform/network/common/iec61850networkvalidation.cpp
    ${PMG_STYLE_SOURCE}/platform/network/common/iec61850timesyncconfig.cpp
    ${PMG_STYLE_SOURCE}/platform/network/common/receivernetworkplan.cpp
    ${PMG_STYLE_SOURCE}/pointmatchguide.qrc)
target_include_directories(pmg_uistyle_test PRIVATE ${PMG_STYLE_SOURCE})
target_link_libraries(pmg_uistyle_test PRIVATE Qt5::Widgets Qt5::Test Qt5::Svg Qt5::Network)
if(WIN32)
    target_link_libraries(pmg_uistyle_test PRIVATE dwmapi)
endif()
target_compile_features(pmg_uistyle_test PRIVATE cxx_std_17)
target_compile_definitions(pmg_uistyle_test PRIVATE PMG_STYLE_SOURCE_DIR="${PMG_STYLE_SOURCE}")
if(MSVC)
    target_compile_options(pmg_uistyle_test PRIVATE /utf-8)
endif()
set_target_properties(pmg_uistyle_test PROPERTIES AUTOMOC ON AUTOUIC ON AUTORCC ON
    AUTOUIC_SEARCH_PATHS
        "${PMG_STYLE_SOURCE}/app;${PMG_STYLE_SOURCE}/ui/dialogs;${PMG_STYLE_SOURCE}/ui/components/network;${PMG_STYLE_SOURCE}/ui/pages/import;${PMG_STYLE_SOURCE}/ui/pages/network")
add_test(NAME uistyle COMMAND pmg_uistyle_test -o -,txt)
if(WIN32)
    get_filename_component(PMG_STYLE_QT_ROOT "${Qt5_DIR}/../../.." ABSOLUTE)
    set_tests_properties(uistyle PROPERTIES TIMEOUT 60 LABELS "ui;regression;smoke"
        ENVIRONMENT
            "PATH=${PMG_STYLE_QT_ROOT}/bin;QT_QPA_PLATFORM=offscreen;QT_QPA_PLATFORM_PLUGIN_PATH=${PMG_STYLE_QT_ROOT}/plugins/platforms")
else()
    set_tests_properties(uistyle PROPERTIES TIMEOUT 60 LABELS "ui;regression;smoke"
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

add_executable(pmg_windowchrome_test
    windowchrometest.cpp
    ${PMG_STYLE_SOURCE}/ui/widgets/windowchrome.cpp
    ${PMG_STYLE_SOURCE}/ui/widgets/windowchrome.h
    ${PMG_STYLE_SOURCE}/ui/theme/themedicon.cpp
    ${PMG_STYLE_SOURCE}/ui/theme/themedicon.h
    ${PMG_STYLE_SOURCE}/pointmatchguide.qrc)
target_include_directories(pmg_windowchrome_test PRIVATE ${PMG_STYLE_SOURCE})
target_link_libraries(pmg_windowchrome_test PRIVATE Qt5::Widgets Qt5::Test Qt5::Svg)
target_compile_features(pmg_windowchrome_test PRIVATE cxx_std_17)
if(MSVC)
    target_compile_options(pmg_windowchrome_test PRIVATE /utf-8)
endif()
if(WIN32)
    target_link_libraries(pmg_windowchrome_test PRIVATE dwmapi)
endif()
set_target_properties(pmg_windowchrome_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC ON)
add_test(NAME windowchrome COMMAND pmg_windowchrome_test -o -,txt)
if(WIN32)
    set_tests_properties(windowchrome PROPERTIES TIMEOUT 30 LABELS "ui;regression;windows"
        ENVIRONMENT
            "PATH=${PMG_STYLE_QT_ROOT}/bin;QT_QPA_PLATFORM=windows;QT_QPA_PLATFORM_PLUGIN_PATH=${PMG_STYLE_QT_ROOT}/plugins/platforms")
    foreach(scale IN ITEMS 1 1.25 1.5 2)
        add_test(NAME windowchrome-dpi-${scale} COMMAND pmg_windowchrome_test
            -o "${CMAKE_CURRENT_BINARY_DIR}/windowchrome-dpi-${scale}.txt,txt")
        set_tests_properties(windowchrome-dpi-${scale} PROPERTIES
            TIMEOUT 30 RUN_SERIAL TRUE LABELS "ui;regression;windows"
            ENVIRONMENT
                "PATH=${PMG_STYLE_QT_ROOT}/bin;QT_QPA_PLATFORM=windows;QT_QPA_PLATFORM_PLUGIN_PATH=${PMG_STYLE_QT_ROOT}/plugins/platforms;QT_SCALE_FACTOR=${scale}")
    endforeach()
else()
    set_tests_properties(windowchrome PROPERTIES TIMEOUT 30 LABELS "ui;regression"
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
