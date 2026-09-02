cmake_minimum_required(VERSION 3.16)
# 导入与查看测试，复用真实存储；不构建或启动主程序。
get_filename_component(PMG_IMPORT_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
add_executable(pmg_importux_test
    ../importuxtest.cpp
    ${PMG_IMPORT_SOURCE}/ui/importpagewidget.cpp
    ${PMG_IMPORT_SOURCE}/ui/importfilerow.cpp
    ${PMG_IMPORT_SOURCE}/pointmatchguide.qrc
    ${PMG_IMPORT_SOURCE}/ui/dialogs/filecontentdialog.cpp
    ${PMG_IMPORT_SOURCE}/ui/dialogs/filecontentviewstate.cpp
    ${PMG_IMPORT_SOURCE}/ui/dialogs/filecontentdialog.h
    ${PMG_IMPORT_SOURCE}/ui/dialogs/filecontentdialog.ui
    ${PMG_IMPORT_SOURCE}/models/importfilestatus.cpp
    ${PMG_IMPORT_SOURCE}/core/pendingfileimport.cpp
    ${PMG_IMPORT_SOURCE}/core/projectmanager.cpp
    ${PMG_IMPORT_SOURCE}/import/excelimportworker.cpp
    ${PMG_IMPORT_SOURCE}/report/excelreportwriter.cpp
    ${PMG_IMPORT_SOURCE}/core/dbmanager.cpp
    ${PMG_IMPORT_SOURCE}/core/refmatcher.cpp
    ${PMG_IMPORT_SOURCE}/core/sequenceforwarding.cpp
    ${PMG_IMPORT_SOURCE}/core/gatewaynetworkpolicy.cpp
    ${PMG_IMPORT_SOURCE}/store/configstore.cpp
    ${PMG_IMPORT_SOURCE}/store/projectstore.cpp
    ${PMG_IMPORT_SOURCE}/store/channelconfigstore.cpp
    ${PMG_IMPORT_SOURCE}/store/iedstore.cpp
    ${PMG_IMPORT_SOURCE}/store/pointtablestore.cpp
    ${PMG_IMPORT_SOURCE}/store/mappingstore.cpp
    ${PMG_IMPORT_SOURCE}/store/pointmatchconfigstore.cpp
    ${PMG_IMPORT_SOURCE}/store/pointtableimportconfigstore.cpp
    ${PMG_IMPORT_SOURCE}/store/masterstationpointmatchstore.cpp
    ${PMG_IMPORT_SOURCE}/store/backendverificationstore.cpp
    ${PMG_IMPORT_SOURCE}/store/sequenceforwardingstore.cpp)
target_include_directories(pmg_importux_test PRIVATE ${PMG_IMPORT_SOURCE} ${PMG_IMPORT_SOURCE}/core)
target_link_libraries(pmg_importux_test PRIVATE Qt5::Widgets Qt5::Svg Qt5::Sql Qt5::Test Qt5::Concurrent PowerComm::Data QXlsx::QXlsx)
target_compile_features(pmg_importux_test PRIVATE cxx_std_17)
target_compile_definitions(pmg_importux_test PRIVATE PMG_IMPORT_SOURCE_DIR="${PMG_IMPORT_SOURCE}")
if(MSVC)
    target_compile_options(pmg_importux_test PRIVATE /utf-8)
endif()
set_target_properties(pmg_importux_test PROPERTIES AUTOMOC ON AUTOUIC ON AUTORCC ON WIN32_EXECUTABLE FALSE)
add_test(NAME importux COMMAND pmg_importux_test -o -,txt)
set_tests_properties(importux PROPERTIES TIMEOUT 90 LABELS "ui;integration;import" ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
