# pointmatch 模块测试目标。由 test/tests.cmake 统一引入。

add_executable(pmg_projectmode_test
    test/pointmatch/projectmodetest.cpp
    pointmatch/common/core/projectmode.cpp
)
target_include_directories(pmg_projectmode_test PRIVATE
    ${PROJECT_SOURCE_DIR}
)
target_link_libraries(pmg_projectmode_test PRIVATE Qt5::Core)
add_test(NAME projectmode COMMAND pmg_projectmode_test)

add_executable(pmg_sequenceforwardingtable_test
    test/pointmatch/sequenceforwardingtabletest.cpp
    pointmatch/sequenceforwarding/ui/sequenceforwardingtable.cpp
    pointmatch/sequenceforwarding/core/sequenceforwarding.cpp
    projectdata/matching/gatewaynetworkpolicy.cpp)
target_include_directories(pmg_sequenceforwardingtable_test PRIVATE
    ${PROJECT_SOURCE_DIR}

)
target_link_libraries(pmg_sequenceforwardingtable_test PRIVATE Qt5::Widgets)
set_target_properties(pmg_sequenceforwardingtable_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME sequenceforwardingtable COMMAND pmg_sequenceforwardingtable_test)
set_tests_properties(sequenceforwardingtable PROPERTIES TIMEOUT 30 LABELS "ui;sequenceforwarding")

add_executable(pmg_sequenceforwardingengine_test
    test/pointmatch/sequenceforwardingenginetest.cpp
    pointmatch/sequenceforwarding/core/sequenceforwardingengine.cpp
    pointmatch/sequenceforwarding/core/sequenceforwardingengine.h
    pointmatch/sequenceforwarding/core/sequenceforwarding.cpp
    pointmatch/sequenceforwarding/core/sequenceforwarding.h
    projectdata/matching/gatewaynetworkpolicy.cpp
    pointmatch/common/core/pointmatchtransport.h
)
target_include_directories(pmg_sequenceforwardingengine_test PRIVATE
    ${PROJECT_SOURCE_DIR}

)
target_link_libraries(pmg_sequenceforwardingengine_test PRIVATE Qt5::Core)
set_target_properties(pmg_sequenceforwardingengine_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME sequenceforwardingengine COMMAND pmg_sequenceforwardingengine_test --engine)
add_test(NAME sequenceforwardingpolicy COMMAND pmg_sequenceforwardingengine_test --policy)

add_executable(pmg_sequenceforwardingstore_test
    test/pointmatch/sequenceforwardingstoretest.cpp
    pointmatch/sequenceforwarding/core/sequenceforwarding.cpp
    pointmatch/sequenceforwarding/core/sequenceforwarding.h
    projectdata/matching/gatewaynetworkpolicy.cpp
    pointmatch/sequenceforwarding/core/sequenceforwardingengine.cpp
    pointmatch/sequenceforwarding/core/sequenceforwardingengine.h
    pointmatch/common/core/pointmatchtransport.h
    pointmatch/sequenceforwarding/store/sequenceforwardingstore.cpp
    pointmatch/sequenceforwarding/store/sequenceforwardingstore.h
)
target_include_directories(pmg_sequenceforwardingstore_test PRIVATE
    ${PROJECT_SOURCE_DIR}

    ${PROJECT_SOURCE_DIR}/store
)
target_link_libraries(pmg_sequenceforwardingstore_test PRIVATE Qt5::Core Qt5::Sql)
set_target_properties(pmg_sequenceforwardingstore_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME sequenceforwardingstore COMMAND pmg_sequenceforwardingstore_test --store)
add_test(NAME sequenceforwardingpersistence COMMAND pmg_sequenceforwardingstore_test --persistence)

add_executable(pmg_sequenceforwardingreport_test
    test/pointmatch/sequenceforwardingreporttest.cpp
    pointmatch/sequenceforwarding/report/sequenceforwardingreportbuilder.cpp
    pointmatch/sequenceforwarding/report/sequenceforwardingreportbuilder.h
    pointmatch/sequenceforwarding/report/sequenceforwardingreportexport.cpp
    pointmatch/sequenceforwarding/report/sequenceforwardingreportexport.h
    pointmatch/sequenceforwarding/core/sequenceforwarding.cpp
    pointmatch/sequenceforwarding/core/sequenceforwarding.h
    projectdata/matching/gatewaynetworkpolicy.cpp
    pointmatch/common/core/projectmode.cpp
    pointmatch/common/core/projectmode.h
)
target_include_directories(pmg_sequenceforwardingreport_test PRIVATE
    ${PROJECT_SOURCE_DIR}

)
target_link_libraries(pmg_sequenceforwardingreport_test PRIVATE
    Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Sql QXlsx::QXlsx PowerComm::Data)
set_target_properties(pmg_sequenceforwardingreport_test PROPERTIES
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME sequenceforwardingreport COMMAND pmg_sequenceforwardingreport_test --excel)
add_test(NAME sequenceforwardingpdfreport COMMAND pmg_sequenceforwardingreport_test --pdf)
add_test(NAME sequenceforwardingreportbuilder COMMAND pmg_sequenceforwardingreport_test --builder)

add_executable(pmg_masterstationpointmatchengine_test
    test/pointmatch/masterstationpointmatchenginetest.cpp
    pointmatch/masterstationpointmatch/core/masterstationpointmatchengine.cpp
    pointmatch/common/core/pointmatchtransport.h
)
target_include_directories(pmg_masterstationpointmatchengine_test PRIVATE
    ${PROJECT_SOURCE_DIR}

)
target_link_libraries(pmg_masterstationpointmatchengine_test PRIVATE Qt5::Core)
set_target_properties(pmg_masterstationpointmatchengine_test PROPERTIES AUTOUIC OFF AUTORCC OFF)
add_test(NAME masterstationpointmatchengine COMMAND pmg_masterstationpointmatchengine_test)

add_executable(pmg_masterstationpointmatchstore_test
    test/pointmatch/masterstationpointmatchstoretest.cpp
    pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.cpp
    pointmatch/masterstationpointmatch/core/masterstationpointmatchengine.cpp
    pointmatch/common/core/pointmatchtransport.h
)
target_include_directories(pmg_masterstationpointmatchstore_test PRIVATE
    ${PROJECT_SOURCE_DIR}

)
target_link_libraries(pmg_masterstationpointmatchstore_test PRIVATE Qt5::Core Qt5::Sql)
set_target_properties(pmg_masterstationpointmatchstore_test PROPERTIES AUTOUIC OFF AUTORCC OFF)
add_test(NAME masterstationpointmatchstore COMMAND pmg_masterstationpointmatchstore_test)

add_executable(pmg_masterstationreportbuilder_test
    test/pointmatch/masterstationreportbuildertest.cpp
    pointmatch/masterstationpointmatch/report/masterstationreportbuilder.cpp
)
target_include_directories(pmg_masterstationreportbuilder_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_masterstationreportbuilder_test PRIVATE
    Qt5::Core
    Qt5::Sql
    PowerComm::Data
)
set_target_properties(pmg_masterstationreportbuilder_test PROPERTIES AUTOUIC OFF AUTORCC OFF)
add_test(NAME masterstationreportbuilder COMMAND pmg_masterstationreportbuilder_test)

add_executable(pmg_corelogic_test
    test/pointmatch/corelogictest.cpp
    pointmatch/common/core/ptmverifier.cpp
    projectdata/matching/refmatcher.cpp
    projectdata/matching/gatewaynetworkpolicy.cpp
    pointmatch/stationremotecheck/core/backendverifier.cpp
    projectdata/matching/powerdictmanager.cpp
    projectdata/matching/powerpointenginepro.cpp
)
target_include_directories(pmg_corelogic_test PRIVATE
    ${PROJECT_SOURCE_DIR}

)
target_link_libraries(pmg_corelogic_test PRIVATE Qt5::Core Qt5::Concurrent PowerComm::Data)
set_target_properties(pmg_corelogic_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME corelogic COMMAND pmg_corelogic_test)

add_executable(pmg_reportintegrity_test
    test/report/reportintegritytest.cpp
    report/reportintegrity.cpp
    report/reportintegrity.h
)
target_include_directories(pmg_reportintegrity_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_reportintegrity_test PRIVATE Qt5::Core)
set_target_properties(pmg_reportintegrity_test PROPERTIES
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME reportintegrity COMMAND pmg_reportintegrity_test)

add_executable(pmg_pointmatchconfigstore_test
    test/pointmatch/pointmatchconfigstoretest.cpp
    store/configuration/pointmatchconfigstore.cpp
)
target_include_directories(pmg_pointmatchconfigstore_test PRIVATE
    ${PROJECT_SOURCE_DIR}

    ${PROJECT_SOURCE_DIR}/store
)
target_link_libraries(pmg_pointmatchconfigstore_test PRIVATE Qt5::Core Qt5::Sql)
set_target_properties(pmg_pointmatchconfigstore_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME pointmatchconfigstore COMMAND pmg_pointmatchconfigstore_test)

add_executable(pmg_pointmatchselection_test
    test/pointmatch/pointmatchselectiontest.cpp
)
target_include_directories(pmg_pointmatchselection_test PRIVATE
    ${PROJECT_SOURCE_DIR}

)
target_link_libraries(pmg_pointmatchselection_test PRIVATE Qt5::Core)
set_target_properties(pmg_pointmatchselection_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME pointmatchselection COMMAND pmg_pointmatchselection_test)

add_executable(pmg_stationremotecheckpolicy_test
    test/pointmatch/stationremotecheckpolicytest.cpp
)
target_include_directories(pmg_stationremotecheckpolicy_test PRIVATE
    ${PROJECT_SOURCE_DIR}

)
target_link_libraries(pmg_stationremotecheckpolicy_test PRIVATE Qt5::Core PowerComm::Common)
set_target_properties(pmg_stationremotecheckpolicy_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME stationremotecheckpolicy COMMAND pmg_stationremotecheckpolicy_test)

add_executable(pmg_backendverificationstore_test
    test/pointmatch/backendverificationstoretest.cpp
    pointmatch/stationremotecheck/store/backendverificationstore.cpp
)
target_include_directories(pmg_backendverificationstore_test PRIVATE
    ${PROJECT_SOURCE_DIR}

)
target_link_libraries(pmg_backendverificationstore_test PRIVATE Qt5::Core Qt5::Sql)
set_target_properties(pmg_backendverificationstore_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME backendverificationstore COMMAND pmg_backendverificationstore_test)

add_executable(pmg_masterstationrowfilter_test
    test/pointmatch/masterstationrowfiltertest.cpp
)
target_include_directories(pmg_masterstationrowfilter_test PRIVATE
    ${PROJECT_SOURCE_DIR}

)
target_link_libraries(pmg_masterstationrowfilter_test PRIVATE Qt5::Core)
set_target_properties(pmg_masterstationrowfilter_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME masterstationrowfilter COMMAND pmg_masterstationrowfilter_test)

add_library(pmg_pointmatch_layer_compile_test OBJECT
    app/main.cpp
    platform/timesync/iec61850timesyncservice.cpp
    platform/timesync/iec61850timesyncservice.h
    platform/timesync/continuoussntprunner.cpp
    platform/timesync/continuoussntprunner.h
    platform/network/windows/windowsnetworkbroker.cpp
    platform/network/windows/windowsnetworkbroker.h
    projectdata/import/pendingfileimport.cpp
    ui/pages/import/importfilestatus.cpp
    ui/controllers/importfilecards.cpp
    ui/pages/import/importpagewidget.cpp
    ui/pages/import/importfilerow.cpp
    ${RECEIVER_NETWORK_SOURCES}
    app/mainwindow.cpp
    app/mainwindowcontrollerbindings.cpp
    app/mainwindowcontrollerbindings.h
    tools/launcher/applauncherdialog.cpp
    tools/launcher/applauncherdialog.h
    tools/launcher/applauncherdialog.ui
    projectdata/compare/filedifference.cpp
    tools/filediff/filediffdialog.cpp
    tools/filediff/filediffdialog.h
    tools/filediff/filediffdialog.ui
    pointmatch/masterstationsimulation/ui/masterstationsimulationcontroller.cpp
    pointmatch/masterstationsimulation/ui/masterstationsimulationcontroller.h
    ui/dialogs/logwindow.h
    ui/dialogs/logwindow.ui
    ui/dialogs/logindialog.cpp
    ui/dialogs/logindialog.h
    ui/dialogs/logindialog.ui
    ui/dialogs/usermanagerdialog.cpp
    ui/dialogs/usermanagerdialog.h
    ui/dialogs/usermanagerdialog.ui
    ui/dialogs/projecteditdialog.h
    ui/dialogs/projecteditdialog.ui
    platform/network/linux/linuxdirectlinkrouteexecutor.cpp
    platform/network/linux/linuxdirectlinkroutetransaction.cpp
    integration/powercomm/dataparsers.h
    projectdata/validate/filevalidationworker.h
    projectdata/import/scdworker.h
    projectdata/import/scdwriteworker.h
    projectdata/import/rcdimportworker.cpp
    projectdata/import/rcdimportworker.h
    pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.cpp
    pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.h
    store/facade/dbmanager.cpp
    pointmatch/masterstationsimulation/store/preacceptancestore.cpp
    platform/network/common/iec61850dualnetworkpolicy.cpp
    platform/network/common/iec61850networkhealth.cpp
    platform/network/common/iec61850clientreadinesspolicy.cpp
    platform/network/common/iec61850clientreadinesspolicy.h
    platform/network/common/networkconfigurationexecutor.cpp
    platform/network/common/networkdhcpconfiguration.cpp
    platform/network/common/networkinterfacequery.cpp
    platform/privilege/privilegedprocesslauncher.cpp
    platform/network/linux/linuxdirectlinkroutepolicy.cpp
    platform/network/linux/linuxdirectlinkroutepolicy.h
    pointmatch/stationremotecheck/store/stationremotechecklegacy.cpp
    pointmatch/stationremotecheck/core/stationremotecheckdata.h
    pointmatch/stationremotecheck/core/stationremotecheckengine.cpp
    pointmatch/sequenceforwarding/core/sequenceforwardingengine.cpp
    pointmatch/sequenceforwarding/core/sequenceforwardingengine.h
    projectdata/matching/gatewaynetworkpolicy.cpp
    pointmatch/masterstationpointmatch/core/masterstationpointmatchengine.cpp
    pointmatch/masterstationpointmatch/core/masterstationpointmatchengine.h
    pointmatch/common/core/pointmatchtransport.h
    report/reporttypes.h
    report/reportintegrity.cpp
    report/reportintegrity.h
    report/reportpdfwriter.cpp
    report/reportpdfwriter.h
    report/excelreportwriter.cpp
    report/excelreportwriter.h
    pointmatch/masterstationpointmatch/report/masterstationreportbuilder.cpp
    pointmatch/masterstationpointmatch/report/masterstationreportbuilder.h
    pointmatch/report/pointmatchreportbuilder.cpp
    pointmatch/report/pointmatchreportdata.cpp
    pointmatch/report/pointmatchreportbuilder.h
    pointmatch/sequenceforwarding/report/sequenceforwardingreportexport.cpp
    pointmatch/sequenceforwarding/report/sequenceforwardingreportexport.h
    pointmatch/sequenceforwarding/report/sequenceforwardingreportbuilder.cpp
    pointmatch/sequenceforwarding/report/sequenceforwardingreportbuilder.h
    pointmatch/common/ui/pointmatchtransportadapter.cpp
    pointmatch/common/ui/pointmatchtransportadapter.h
    pointmatch/common/ui/pointmatchstatus.cpp
    pointmatch/common/ui/pointmatchstatus.h
    ui/controllers/importcontroller.cpp
    ui/controllers/importcontroller.h
    ui/context/projectuicontext.h
    ui/controllers/validationcontroller.cpp
    ui/controllers/validationcontroller.h
    ui/pages/validation/mappingmanagerdialog.cpp
    ui/pages/validation/mappingmanagerdialog.h
    ui/pages/validation/mappingmanagerdialog.ui
    ui/pages/import/filecontentdialog.cpp
    ui/pages/import/filecontentviewstate.cpp
    ui/pages/import/filecontentdialog.h
    ui/pages/import/filecontentdialog.ui
    ui/pages/import/masteroffsetdialog.cpp
    ui/pages/import/masteroffsetdialog.h
    ui/pages/import/masteroffsetdialog.ui
    ui/pages/import/importscddialog.h
    ui/pages/import/importscddialog.ui
    pointmatch/stationremotecheck/ui/stationremotecheckcontroller.cpp
    pointmatch/masterstationpointmatch/ui/masterstationpointmatchcontroller.cpp
    pointmatch/masterstationpointmatch/ui/masterstationpointmatchcontroller.h
    pointmatch/sequenceforwarding/core/sequenceforwardingmapping.cpp
    pointmatch/sequenceforwarding/ui/sequenceforwardingcontroller.cpp
    pointmatch/sequenceforwarding/ui/sequenceforwardingmanualsession.cpp
    pointmatch/sequenceforwarding/ui/sequenceforwardingtable.cpp
    pointmatch/sequenceforwarding/ui/sequenceforwardingtable.h
    pointmatch/sequenceforwarding/ui/sequenceforwardingcontroller.h
    ui/controllers/reportpagecontroller.cpp
    ui/controllers/reportpagecontroller.h
    ui/helpers/operationauthorizationfilter.cpp
    ui/helpers/operationauthorizationfilter.h
    pointmatch/stationremotecheck/ui/backendverifycontroller.cpp
    pointmatch/stationremotecheck/ui/backendverifycontroller.h
    pointmatch/stationremotecheck/store/backendverificationstore.cpp
    pointmatch/stationremotecheck/store/backendverificationstore.h
ui/controllers/networkconfigcontroller.cpp
    ui/controllers/linuxdirectlinkroutecontroller.cpp
    ui/controllers/linuxdirectlinkroutecontroller.h
    ui/controllers/channelconfigcontroller.cpp
    ui/controllers/channelconfigcontroller.h
    ui/controllers/channelconfigreceivernetwork.cpp
    ui/controllers/networkreceiverapply.cpp
    ui/controllers/receivernetworkapplycontroller.cpp
    ui/controllers/receivernetworkapplycontroller.h
    simulation/ui/simu104controller.cpp
    simulation/ui/simu104controller.h
    simulation/ui/simu61850controller.cpp
    simulation/ui/simu61850controllergoose.cpp
    simulation/ui/simu61850controllerupdates.cpp
    simulation/ui/simu61850controllersessions.cpp
    simulation/ui/simu61850networkstart.cpp
    ui/widgets/framepreviewbuffer.cpp
    ui/widgets/framepreviewbuffer.h
    ui/widgets/communicationeventwidget.cpp
    ui/widgets/communicationeventwidget.h
    ui/widgets/framepreviewwidget.cpp
    ui/widgets/framepreviewwidget.h
    tools/iec104client/iec104clientdialog.cpp
    tools/iec104client/iec104clientdialog.h
    tools/iec104client/iec104clientdialog.ui
    tools/iec104server/iec104serverdialog.cpp
    tools/iec104server/iec104serverdialog.h
    tools/iec104server/iec104serverdialog.ui
    simulation/ui/simu61850controller.h
    ui/components/network/iec61850networkconfigwidget.cpp
    ui/components/network/iec61850networkconfigwidget.h
    ui/components/network/iec61850networkconfigwidget.ui
    platform/network/common/iec61850networkvalidation.cpp
    platform/network/common/iec61850networkvalidation.h
    platform/network/common/iec61850networkrequestbuilder.cpp
    platform/network/common/iec61850networkrequestbuilder.h
    platform/network/common/iec61850networktypes.h
    ui/models/columnfilterproxymodel.cpp
    ui/widgets/filterheaderview.cpp
    simulation/models/simu104model.cpp
    simulation/models/simu104model.h
    simulation/models/simu104filterproxy.cpp
    simulation/models/simu104filterproxy.h
    simulation/models/simu61850model.cpp
    simulation/models/simu61850model.h
    simulation/models/simu61850filterproxy.cpp
    simulation/models/simu61850filterproxy.h
    simulation/core/simu104pointbuilder.cpp
    simulation/core/simu104pointbuilder.h
    simulation/core/simu61850pointbuilder.cpp
    simulation/core/simu61850pointbuilder.h
    simulation/core/simulationpointtypes.h
    store/metadata/passwordsecurity.cpp
    store/metadata/passwordsecurity.h
    platform/network/common/iec61850receiverconfig.cpp
    platform/network/common/iec61850timesyncconfig.cpp
    ui/pages/network/iec61850receiverconfigwidget.cpp
    ui/pages/network/iec61850receiverconfigwidget.h
    ui/pages/network/iec61850receiverconfigwidget.ui
    tools/filetransfer/core/remotefileinfo.cpp
    tools/filetransfer/core/remotefileinfo.h
    tools/filetransfer/core/fileformatutil.cpp
    tools/filetransfer/core/fileformatutil.h
    tools/filetransfer/core/filetransferstatemachine.cpp
    tools/filetransfer/core/filetransferstatemachine.h
    tools/filetransfer/ui/filetransfercontroller.cpp
    tools/filetransfer/ui/filetransfercontroller.h
    tools/filetransfer/ui/filetransferdialog.cpp
    tools/filetransfer/ui/filetransferdialog.h
    tools/filetransfer/ui/filetransferdialog.ui
    app/mainwindow.ui
)
target_compile_definitions(pmg_pointmatch_layer_compile_test PRIVATE
    PMG_PRODUCT_VERSION="${PROJECT_VERSION}")
if(WIN32)
    target_sources(pmg_pointmatch_layer_compile_test PRIVATE
        platform/network/windows/windowsnetworkconfigurationexecutor.cpp
        platform/network/windows/windowsnetworkinterfacequery.cpp)
else()
    target_sources(pmg_pointmatch_layer_compile_test PRIVATE
        platform/network/linux/linuxnetworkconfigurationexecutor.cpp
        platform/network/linux/linuxnetworkinterfacequery.cpp)
endif()
target_include_directories(pmg_pointmatch_layer_compile_test PRIVATE
    ${PROJECT_SOURCE_DIR}

    ${PROJECT_SOURCE_DIR}/tools/filetransfer/core
    ${PROJECT_SOURCE_DIR}/app
    ${PROJECT_SOURCE_DIR}/ui/controllers
    ${PROJECT_SOURCE_DIR}/ui/models
    ${PROJECT_SOURCE_DIR}/ui
    ${PROJECT_SOURCE_DIR}/ui/dialogs
    ${PROJECT_SOURCE_DIR}/ui/widgets
    ${PROJECT_SOURCE_DIR}/ui/widgets/modeslideshow
    ${PROJECT_SOURCE_DIR}/tools/filetransfer/ui
)
target_link_libraries(pmg_pointmatch_layer_compile_test PRIVATE
    Qt5::Concurrent
    Qt5::Core Qt5::Widgets Qt5::Svg Qt5::Sql Qt5::Network QXlsx::QXlsx
    PowerComm::IEC104 PowerComm::IEC61850 PowerComm::FileTransfer PowerComm::Data
    PowerComm::TimeSync PowerComm::PlatformHelpers PowerComm::EquipmentIcons
    PowerComm::Logging)

add_subdirectory(test/pointmatch/sequenceforwardingselection)
