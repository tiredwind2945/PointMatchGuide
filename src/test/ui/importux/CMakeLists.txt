cmake_minimum_required(VERSION 3.16)
# 导入与查看测试，复用真实存储；不构建或启动主程序。
get_filename_component(PMG_IMPORT_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
add_executable(pmg_importux_test
    importuxtest.cpp
    ${PMG_IMPORT_SOURCE}/ui/pages/import/importpagewidget.cpp
    ${PMG_IMPORT_SOURCE}/ui/pages/import/importfilerow.cpp
    ${PMG_IMPORT_SOURCE}/pointmatchguide.qrc
    ${PMG_IMPORT_SOURCE}/ui/pages/import/filecontentdialog.cpp
    ${PMG_IMPORT_SOURCE}/ui/pages/import/filecontentviewstate.cpp
    ${PMG_IMPORT_SOURCE}/ui/pages/import/filecontentdialog.h
    ${PMG_IMPORT_SOURCE}/ui/pages/import/filecontentdialog.ui
    ${PMG_IMPORT_SOURCE}/ui/pages/import/importfilestatus.cpp
    ${PMG_IMPORT_SOURCE}/ui/pages/import/importscddialog.cpp
    ${PMG_IMPORT_SOURCE}/ui/pages/import/importscddialog.ui
    ${PMG_IMPORT_SOURCE}/ui/pages/import/masteroffsetdialog.cpp
    ${PMG_IMPORT_SOURCE}/ui/pages/import/masteroffsetdialog.ui
    ${PMG_IMPORT_SOURCE}/ui/controllers/importcontroller.cpp
    ${PMG_IMPORT_SOURCE}/ui/controllers/importfilecards.cpp
    ${PMG_IMPORT_SOURCE}/projectdata/import/pendingfileimport.cpp
    ${PMG_IMPORT_SOURCE}/projectdata/import/projectmanager.cpp
    ${PMG_IMPORT_SOURCE}/projectdata/import/cimeimportworker.cpp
    ${PMG_IMPORT_SOURCE}/projectdata/import/excelimportworker.cpp
    ${PMG_IMPORT_SOURCE}/projectdata/import/masterpointtablepreview.cpp
    ${PMG_IMPORT_SOURCE}/projectdata/import/rcdimportworker.cpp
    ${PMG_IMPORT_SOURCE}/projectdata/import/rcdpointtablepreview.cpp
    ${PMG_IMPORT_SOURCE}/projectdata/import/scdwriteworker.cpp
    ${PMG_IMPORT_SOURCE}/projectdata/import/scdworker.h
    ${PMG_IMPORT_SOURCE}/projectdata/mapping/mappingrebuild.cpp
    ${PMG_IMPORT_SOURCE}/report/excelreportwriter.cpp
    ${PMG_IMPORT_SOURCE}/store/facade/dbmanager.cpp
    ${PMG_IMPORT_SOURCE}/pointmatch/masterstationsimulation/store/preacceptancestore.cpp
    ${PMG_IMPORT_SOURCE}/projectdata/matching/refmatcher.cpp
    ${PMG_IMPORT_SOURCE}/pointmatch/sequenceforwarding/core/sequenceforwarding.cpp
    ${PMG_IMPORT_SOURCE}/projectdata/matching/gatewaynetworkpolicy.cpp
    ${PMG_IMPORT_SOURCE}/store/metadata/configstore.cpp
    ${PMG_IMPORT_SOURCE}/store/metadata/projectstore.cpp
    ${PMG_IMPORT_SOURCE}/store/configuration/channelconfigstore.cpp
    ${PMG_IMPORT_SOURCE}/store/pointdata/iedstore.cpp
    ${PMG_IMPORT_SOURCE}/store/pointdata/pointtablestore.cpp
    ${PMG_IMPORT_SOURCE}/store/pointdata/mappingstore.cpp
    ${PMG_IMPORT_SOURCE}/store/configuration/pointmatchconfigstore.cpp
    ${PMG_IMPORT_SOURCE}/store/configuration/pointtableimportconfigstore.cpp
    ${PMG_IMPORT_SOURCE}/logging/logcategories.cpp
    ${PMG_IMPORT_SOURCE}/pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.cpp
    ${PMG_IMPORT_SOURCE}/pointmatch/stationremotecheck/store/backendverificationstore.cpp
    ${PMG_IMPORT_SOURCE}/pointmatch/sequenceforwarding/store/sequenceforwardingstore.cpp)
target_include_directories(pmg_importux_test PRIVATE ${PMG_IMPORT_SOURCE})
target_link_libraries(pmg_importux_test PRIVATE Qt5::Widgets Qt5::Svg Qt5::Sql Qt5::Test Qt5::Concurrent PowerComm::Data QXlsx::QXlsx)
target_compile_features(pmg_importux_test PRIVATE cxx_std_17)
target_compile_definitions(pmg_importux_test PRIVATE PMG_IMPORT_SOURCE_DIR="${PMG_IMPORT_SOURCE}")
if(MSVC)
    target_compile_options(pmg_importux_test PRIVATE /utf-8)
endif()
set_target_properties(pmg_importux_test PROPERTIES AUTOMOC ON AUTOUIC ON AUTORCC ON WIN32_EXECUTABLE FALSE)
add_test(NAME importux COMMAND pmg_importux_test -o -,txt)
set_tests_properties(importux PROPERTIES TIMEOUT 90 LABELS "ui;integration;import")
if(WIN32)
    # SCD Controller 回归包含 QMessageBox，Qt 5.15 Windows 需使用原生后端。
    get_filename_component(PMG_IMPORT_QT_ROOT "${Qt5_DIR}/../../.." ABSOLUTE)
    set_tests_properties(importux PROPERTIES ENVIRONMENT
        "QT_QPA_PLATFORM=windows;QT_QPA_PLATFORM_PLUGIN_PATH=${PMG_IMPORT_QT_ROOT}/plugins/platforms")
else()
    set_tests_properties(importux PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
