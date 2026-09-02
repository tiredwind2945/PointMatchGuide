cmake_minimum_required(VERSION 3.16)
# Independent Qt form tests: do not configure the product or protocol libraries.
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(UiStyleTests LANGUAGES CXX)
    enable_testing()
    find_package(Qt5 5.15 REQUIRED COMPONENTS Widgets Test Svg Network)
endif()
get_filename_component(PMG_STYLE_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
add_executable(pmg_uistyle_test
    uistyletest.cpp uistyletest.h
    ${PMG_STYLE_SOURCE}/custom_widgets/apptheme.cpp
    ${PMG_STYLE_SOURCE}/ui/theme/thememanager.cpp
    ${PMG_STYLE_SOURCE}/ui/theme/themestyle.cpp
    ${PMG_STYLE_SOURCE}/app/mainwindow.ui
    ${PMG_STYLE_SOURCE}/ui/dialogs/projectmanagerdialog.ui
    ${PMG_STYLE_SOURCE}/ui/dialogs/projecteditdialog.ui
    ${PMG_STYLE_SOURCE}/ui/dialogs/logindialog.ui
    ${PMG_STYLE_SOURCE}/ui/dialogs/usermanagerdialog.ui
    ${PMG_STYLE_SOURCE}/ui/dialogs/masteroffsetdialog.ui
    ${PMG_STYLE_SOURCE}/ui/pages/import/importpagewidget.cpp
    ${PMG_STYLE_SOURCE}/ui/pages/import/importpagewidget.h
    ${PMG_STYLE_SOURCE}/ui/pages/import/importpagewidget.ui
    ${PMG_STYLE_SOURCE}/ui/pages/import/importfilerow.cpp
    ${PMG_STYLE_SOURCE}/ui/pages/import/importfilerow.h
    ${PMG_STYLE_SOURCE}/ui/pages/import/importfilerow.ui
    ${PMG_STYLE_SOURCE}/models/importfilestatus.cpp
    ${PMG_STYLE_SOURCE}/custom_widgets/stepbar.cpp
    ${PMG_STYLE_SOURCE}/custom_widgets/stepbar.h
    ${PMG_STYLE_SOURCE}/custom_widgets/wrappinglabel.cpp
    ${PMG_STYLE_SOURCE}/custom_widgets/wrappinglabel.h
    ${PMG_STYLE_SOURCE}/custom_widgets/themepreviewbutton.cpp
    ${PMG_STYLE_SOURCE}/custom_widgets/themepreviewbutton.h
    ${PMG_STYLE_SOURCE}/custom_widgets/communicationeventwidget.cpp
    ${PMG_STYLE_SOURCE}/custom_widgets/communicationeventwidget.h
    ${PMG_STYLE_SOURCE}/custom_widgets/framepreviewbuffer.cpp
    ${PMG_STYLE_SOURCE}/custom_widgets/framepreviewbuffer.h
    ${PMG_STYLE_SOURCE}/custom_widgets/framepreviewwidget.cpp
    ${PMG_STYLE_SOURCE}/custom_widgets/framepreviewwidget.h
    ${PMG_STYLE_SOURCE}/custom_widgets/iec61850networkconfigwidget.cpp
    ${PMG_STYLE_SOURCE}/custom_widgets/iec61850networkconfigwidget.h
    ${PMG_STYLE_SOURCE}/custom_widgets/iec61850networkconfigwidget.ui
    ${PMG_STYLE_SOURCE}/ui/pages/network/iec61850receiverconfigwidget.cpp
    ${PMG_STYLE_SOURCE}/ui/pages/network/iec61850receiverconfigwidget.h
    ${PMG_STYLE_SOURCE}/ui/pages/network/iec61850receiverconfigwidget.ui
    ${PMG_STYLE_SOURCE}/core/iec61850receiverconfig.cpp
    ${PMG_STYLE_SOURCE}/core/iec61850networkvalidation.cpp
    ${PMG_STYLE_SOURCE}/core/iec61850timesyncconfig.cpp
    ${PMG_STYLE_SOURCE}/core/receivernetworkplan.cpp
    ${PMG_STYLE_SOURCE}/pointmatchguide.qrc)
target_include_directories(pmg_uistyle_test PRIVATE ${PMG_STYLE_SOURCE})
target_link_libraries(pmg_uistyle_test PRIVATE Qt5::Widgets Qt5::Test Qt5::Svg Qt5::Network)
target_compile_features(pmg_uistyle_test PRIVATE cxx_std_17)
target_compile_definitions(pmg_uistyle_test PRIVATE PMG_STYLE_SOURCE_DIR="${PMG_STYLE_SOURCE}")
if(MSVC)
    target_compile_options(pmg_uistyle_test PRIVATE /utf-8)
endif()
set_target_properties(pmg_uistyle_test PROPERTIES AUTOMOC ON AUTOUIC ON AUTORCC ON
    AUTOUIC_SEARCH_PATHS
        "${PMG_STYLE_SOURCE}/app;${PMG_STYLE_SOURCE}/ui/dialogs;${PMG_STYLE_SOURCE}/ui/pages/import;${PMG_STYLE_SOURCE}/ui/pages/network")
add_test(NAME uistyle COMMAND pmg_uistyle_test -o -,txt)
set_tests_properties(uistyle PROPERTIES TIMEOUT 60 LABELS "ui;regression;smoke"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
