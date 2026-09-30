# projectdata 模块测试目标。由 test/tests.cmake 统一引入。

add_executable(pmg_pointtype_test
    test/projectdata/pointtypetest.cpp
)
target_include_directories(pmg_pointtype_test PRIVATE
    ${PROJECT_SOURCE_DIR}

)
target_link_libraries(pmg_pointtype_test PRIVATE Qt5::Core PowerComm::Common)
add_test(NAME pointtype COMMAND pmg_pointtype_test)

add_executable(pmg_importdatabaseconnection_test
    test/projectdata/importdatabaseconnectiontest.cpp
)
target_include_directories(pmg_importdatabaseconnection_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_importdatabaseconnection_test PRIVATE Qt5::Core Qt5::Sql)
set_target_properties(pmg_importdatabaseconnection_test PROPERTIES
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME importdatabaseconnection COMMAND pmg_importdatabaseconnection_test)

add_executable(pmg_historyeventparser_test
    test/projectdata/historyeventparsertest.cpp
)
target_include_directories(pmg_historyeventparser_test PRIVATE
    ${PROJECT_SOURCE_DIR}
)
target_link_libraries(pmg_historyeventparser_test PRIVATE
    Qt5::Core QXlsx::QXlsx PowerComm::Data)
set_target_properties(pmg_historyeventparser_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME historyeventparser COMMAND pmg_historyeventparser_test)

add_executable(pmg_rcdparser_test
    test/projectdata/rcdparsertest.cpp
)
target_include_directories(pmg_rcdparser_test PRIVATE
    ${PROJECT_SOURCE_DIR}
)
target_link_libraries(pmg_rcdparser_test PRIVATE Qt5::Core PowerComm::Data)
set_target_properties(pmg_rcdparser_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME rcdparser COMMAND pmg_rcdparser_test)

add_executable(pmg_scdvalidator_test
    test/projectdata/scdvalidatortest.cpp
    projectdata/validate/scdvalidator.cpp
    projectdata/matching/refmatcher.cpp
    projectdata/matching/gatewaynetworkpolicy.cpp
)
target_include_directories(pmg_scdvalidator_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/ui/models
    ${PROJECT_SOURCE_DIR}/projectdata/validate
)
target_link_libraries(pmg_scdvalidator_test PRIVATE
    Qt5::Core Qt5::Xml PowerComm::DataModel)
set_target_properties(pmg_scdvalidator_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME scdvalidator COMMAND pmg_scdvalidator_test)

add_executable(pmg_mappingrebuild_test
    test/projectdata/mappingrebuildtest.cpp
    store/pointdata/mappingstore.cpp
    store/pointdata/pointtablestore.cpp
    store/pointdata/iedstore.cpp
    projectdata/mapping/mappingrebuild.cpp
    projectdata/matching/refmatcher.cpp
    projectdata/matching/gatewaynetworkpolicy.cpp
    projectdata/matching/powerdictmanager.cpp
    projectdata/matching/powerpointenginepro.cpp
    pointmatchguide.qrc
)
target_include_directories(pmg_mappingrebuild_test PRIVATE
    ${PROJECT_SOURCE_DIR}

    ${PROJECT_SOURCE_DIR}/store
)
target_link_libraries(pmg_mappingrebuild_test PRIVATE
    Qt5::Core
    Qt5::Sql
    Qt5::Concurrent
    PowerComm::DataModel
)
add_test(NAME mappingrebuild COMMAND pmg_mappingrebuild_test)

add_executable(pmg_coherencecheckworker_test
    test/projectdata/coherencecheckworkertest.cpp
    projectdata/validate/coherencecheckworker.h
    projectdata/validate/coherencecheckworker.cpp
    projectdata/validate/signalreferencecheck.cpp
    projectdata/matching/refmatcher.cpp
    projectdata/matching/gatewaynetworkpolicy.cpp
    projectdata/matching/powerdictmanager.cpp
    projectdata/matching/powerpointenginepro.cpp
    pointmatchguide.qrc
)
target_include_directories(pmg_coherencecheckworker_test PRIVATE
    ${PROJECT_SOURCE_DIR}

    ${PROJECT_SOURCE_DIR}/projectdata/validate
)
target_link_libraries(pmg_coherencecheckworker_test PRIVATE Qt5::Core Qt5::Concurrent PowerComm::DataModel)
set_target_properties(pmg_coherencecheckworker_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC ON)
add_test(NAME coherencecheckworker COMMAND pmg_coherencecheckworker_test)

add_executable(pmg_staticreference_test
    test/projectdata/staticreferencetest.cpp
    projectdata/validate/mappingvalidator.cpp
    projectdata/validate/rcdvalidator.cpp
    projectdata/validate/signalreferencecheck.cpp
    projectdata/matching/refmatcher.cpp
    projectdata/matching/gatewaynetworkpolicy.cpp
)
target_include_directories(pmg_staticreference_test PRIVATE
    ${PROJECT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/projectdata/validate)
target_link_libraries(pmg_staticreference_test PRIVATE Qt5::Core PowerComm::Data)
set_target_properties(pmg_staticreference_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME staticreference COMMAND pmg_staticreference_test)
set_tests_properties(staticreference PROPERTIES LABELS "unit;integration;validation")

add_executable(pmg_staticvalidationstate_test
    test/projectdata/staticvalidationstatetest.cpp projectdata/validate/validationstate.cpp
    projectdata/validate/pointtablevalidator.cpp report/excelreportwriter.cpp pointmatch/sequenceforwarding/core/sequenceforwarding.cpp
    projectdata/matching/gatewaynetworkpolicy.cpp)
target_include_directories(pmg_staticvalidationstate_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_staticvalidationstate_test PRIVATE Qt5::Widgets PowerComm::Data QXlsx::QXlsx)
set_target_properties(pmg_staticvalidationstate_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME staticvalidationstate COMMAND pmg_staticvalidationstate_test)
set_tests_properties(staticvalidationstate PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    LABELS "unit;integration;validation")

add_library(pmg_staticvalidation_ui_compile_test OBJECT
    projectdata/validate/validationstate.cpp
    projectdata/import/rcdimportworker.cpp
    ui/controllers/validationcontroller.cpp
    ui/pages/validation/mappingmanagerdialog.cpp
    report/excelreportwriter.cpp
    app/mainwindow.ui
    ui/pages/validation/mappingmanagerdialog.h
    ui/pages/validation/mappingmanagerdialog.ui
    tools/filediff/filediffdialog.h
    tools/filediff/filediffdialog.ui
)
target_include_directories(pmg_staticvalidation_ui_compile_test PRIVATE
    ${PROJECT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/app
    ${PROJECT_SOURCE_DIR}/ui/controllers ${PROJECT_SOURCE_DIR}/ui/dialogs
    ${PROJECT_SOURCE_DIR}/ui/models ${PROJECT_SOURCE_DIR}/ui/widgets)
target_link_libraries(pmg_staticvalidation_ui_compile_test PRIVATE
    Qt5::Widgets Qt5::Sql Qt5::Network Qt5::Concurrent Qt5::Svg PowerComm::Data QXlsx::QXlsx)
set_target_properties(pmg_staticvalidation_ui_compile_test PROPERTIES
    AUTOMOC ON AUTOUIC ON AUTORCC OFF)

add_test(NAME iec104_smoke COMMAND pmg_104_smoke)

add_executable(pmg_scdversion_test
    test/projectdata/scdversiontest.cpp
)
target_include_directories(pmg_scdversion_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/ui/models
)
target_link_libraries(pmg_scdversion_test PRIVATE
    Qt5::Core Qt5::Xml PowerComm::Data)
add_test(NAME scdversion COMMAND pmg_scdversion_test)

add_executable(pmg_excelimportoffset_test
    test/projectdata/excelimportoffsettest.cpp
    projectdata/import/excelimportworker.cpp
    projectdata/import/masterpointtablepreview.cpp
    projectdata/mapping/mappingrebuild.cpp
    projectdata/matching/refmatcher.cpp
    projectdata/matching/gatewaynetworkpolicy.cpp
    store/pointdata/pointtablestore.cpp
    store/pointdata/mappingstore.cpp
    store/pointdata/iedstore.cpp
    store/configuration/pointtableimportconfigstore.cpp
    store/metadata/projectstore.cpp
    ui/pages/import/masteroffsetdialog.cpp
    ui/pages/import/masteroffsetdialog.ui
)
target_include_directories(pmg_excelimportoffset_test PRIVATE
    ${PROJECT_SOURCE_DIR}

    ${PROJECT_SOURCE_DIR}/store
    ${PROJECT_SOURCE_DIR}/projectdata/import
    ${PROJECT_SOURCE_DIR}/ui/pages/import)
target_link_libraries(pmg_excelimportoffset_test PRIVATE
    PowerComm::Data
    QXlsx
    Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Sql)
set_target_properties(pmg_excelimportoffset_test PROPERTIES
    AUTOMOC ON AUTOUIC ON AUTORCC OFF)
add_custom_command(TARGET pmg_excelimportoffset_test POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${PROJECT_SOURCE_DIR}/../testfile/星中变/星中站信息表0430.xls"
        "$<TARGET_FILE_DIR:pmg_excelimportoffset_test>/legacy-master-points.xls")
add_test(NAME excelimportoffset COMMAND pmg_excelimportoffset_test)

add_executable(pmg_rcdimportoffset_test
    test/projectdata/rcdimportoffsettest.cpp
    projectdata/import/rcdimportworker.cpp
    projectdata/import/rcdpointtablepreview.cpp
    projectdata/mapping/mappingrebuild.cpp
    projectdata/matching/refmatcher.cpp
    projectdata/matching/gatewaynetworkpolicy.cpp
    store/pointdata/pointtablestore.cpp
    store/pointdata/mappingstore.cpp
    store/pointdata/iedstore.cpp
    store/configuration/pointtableimportconfigstore.cpp
    store/metadata/projectstore.cpp
    ui/pages/import/masteroffsetdialog.cpp
    ui/pages/import/masteroffsetdialog.ui
)
target_include_directories(pmg_rcdimportoffset_test PRIVATE
    ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_rcdimportoffset_test PRIVATE
    PowerComm::Data
    Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Sql)
set_target_properties(pmg_rcdimportoffset_test PROPERTIES
    AUTOMOC ON AUTOUIC ON AUTORCC OFF)
if(MSVC)
    target_compile_options(pmg_rcdimportoffset_test PRIVATE /utf-8)
endif()
add_test(NAME rcdimportoffset COMMAND pmg_rcdimportoffset_test)
set_tests_properties(rcdimportoffset PROPERTIES LABELS "projectdata;import")
