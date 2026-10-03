# Shared by the Qt 6 application and its independent tests; no Qt Widgets dependency.
set(PMG_QML_SOURCE_ROOT "${CMAKE_CURRENT_LIST_DIR}/..")
set(PMG_QML_APPLICATION_SOURCES ${PMG_QML_SOURCE_ROOT}/app/qmlmain.cpp)
include(${CMAKE_CURRENT_LIST_DIR}/qmldatadependencies.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/qmlloggingdependencies.cmake)
# QZipWriter moved from Gui to Core in recent Qt; private linkage stays local.
if(NOT TARGET Qt6::GuiPrivate)
    find_package(Qt6 REQUIRED COMPONENTS GuiPrivate)
endif()
# The Store-only regression target also consumes the public point-type header.
find_path(PMG_QML_POWERCOMM_INCLUDE_DIR powercomm/common/pointtype.h
    HINTS "${PMG_QML_POWERCOMM_SOURCE_DIR}/include"
    REQUIRED)
set(PMG_QML_PERFORMANCE_SOURCES
    ${PMG_QML_SOURCE_ROOT}/logging/performancemonitor.cpp
    ${PMG_QML_SOURCE_ROOT}/logging/performancemonitor.h
    ${PMG_QML_SOURCE_ROOT}/logging/performancelog.cpp
    ${PMG_QML_SOURCE_ROOT}/logging/performancelog.h
    ${PMG_QML_SOURCE_ROOT}/platform/diagnostics/processmetrics.cpp
    ${PMG_QML_SOURCE_ROOT}/platform/diagnostics/processmetrics.h)
function(pmg_add_qml_workflow target)
    target_sources(${target} PRIVATE
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationsimulation/report/preacceptancereportbuilder.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationsimulation/report/preacceptancereportbuilder.cpp

        ${PMG_QML_SOURCE_ROOT}/ui/context/workflowprerequisites.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/preacceptancestate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/preacceptancestate.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationsimulation/store/preacceptancetypes.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationsimulation/store/preacceptancestore.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationsimulation/store/preacceptancestore.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationsimulation/store/preacceptancerepository.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationsimulation/store/preacceptancerepository.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationsimulation/core/preacceptancepolicy.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationsimulation/core/preacceptancepolicy.cpp

        ${PMG_QML_SOURCE_ROOT}/projectdata/compare/filedifference.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/compare/filedifference.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/mapping/mappingmaintenance.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/mapping/mappingmaintenance.cpp
        ${PMG_QML_SOURCE_ROOT}/report/tablereportwriter.h
        ${PMG_QML_SOURCE_ROOT}/report/tablereportwriter.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/mappingpagestate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/mappingpagestate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/filecomparisonstate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/filecomparisonstate.cpp

        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationpointmatch/store/masterstationrepository.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationpointmatch/store/masterstationrepository.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/sequenceforwarding/core/sequenceforwardingmapping.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/sequenceforwarding/core/sequenceforwardingmapping.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/sequenceforwarding/store/sequencemanualrepository.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/sequenceforwarding/store/sequencemanualrepository.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/masterstationpointmatchstate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/masterstationpointmatchstate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/sequencemanualstate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/sequencemanualstate.cpp
        ${PMG_QML_SOURCE_ROOT}/store/metadata/projectdatabase.h
        ${PMG_QML_SOURCE_ROOT}/store/metadata/projectdatabase.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/common/models/pointmatchtablemodel.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/common/models/pointmatchtablemodel.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationpointmatch/core/masterstationpointmatchengine.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationpointmatch/core/masterstationpointmatchengine.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationpointmatch/report/masterstationreportbuilder.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationpointmatch/report/masterstationreportbuilder.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/sequenceforwarding/core/sequenceforwardingengine.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/sequenceforwarding/core/sequenceforwardingengine.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/sequenceforwarding/report/sequenceforwardingreportbuilder.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/sequenceforwarding/report/sequenceforwardingreportbuilder.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/sequenceforwarding/report/sequenceforwardingreportexport.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/sequenceforwarding/report/sequenceforwardingreportexport.cpp
        ${PMG_QML_PERFORMANCE_SOURCES}
        ${PMG_QML_SOURCE_ROOT}/store/metadata/accountrepository.cpp
        ${PMG_QML_SOURCE_ROOT}/store/metadata/accountrepository.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/accountstate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/accountstate.h
        ${PMG_QML_SOURCE_ROOT}/logging/logarchive.cpp
        ${PMG_QML_SOURCE_ROOT}/logging/logarchive.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/logexportstate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/logexportstate.h
        ${PMG_QML_SOURCE_ROOT}/logging/logconfiguration.cpp
        ${PMG_QML_SOURCE_ROOT}/logging/logconfiguration.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/logpagestate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/logpagestate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/masterstationdiagnostics.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/masterstationdiagnostics.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/masterstationcommandstate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/masterstationcommandstate.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationsimulation/store/masterstationpointrepository.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationsimulation/store/masterstationpointrepository.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationsimulation/ui/masterstationpointimport.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationsimulation/ui/masterstationpointimport.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/masterstationmonitor.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/masterstationmonitor.h
        ${PMG_QML_SOURCE_ROOT}/store/facade/projectsessionrepository.cpp
        ${PMG_QML_SOURCE_ROOT}/store/facade/projectsessionrepository.h
        ${PMG_QML_SOURCE_ROOT}/store/metadata/recentprojectrepository.cpp
        ${PMG_QML_SOURCE_ROOT}/store/metadata/recentprojectrepository.h
        ${PMG_QML_SOURCE_ROOT}/store/facade/projectmaintenancerepository.cpp
        ${PMG_QML_SOURCE_ROOT}/store/facade/projectmaintenancerepository.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/filecontenttask.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/filecontenttask.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/projectmanagementstate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/projectmanagementstate.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/sequenceforwarding/store/sequenceforwardingstore.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/sequenceforwarding/core/sequenceforwarding.cpp

        ${PMG_QML_SOURCE_ROOT}/pointmatch/report/pointmatchreportdata.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/report/pointmatchreportreader.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/report/pointmatchreportreader.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/report/pointmatchreportexport.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/report/pointmatchreportexport.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/report/pointmatchreportmodel.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/report/pointmatchreportmodel.h
        ${PMG_QML_SOURCE_ROOT}/report/reportexcelwriter.cpp
        ${PMG_QML_SOURCE_ROOT}/report/reportexcelwriter.h
        ${PMG_QML_SOURCE_ROOT}/report/reportpdfwriter.cpp
        ${PMG_QML_SOURCE_ROOT}/report/reportintegrity.cpp
        ${PMG_QML_SOURCE_ROOT}/store/metadata/configstore.cpp
        ${PMG_QML_SOURCE_ROOT}/store/metadata/passwordsecurity.cpp
        ${PMG_QML_SOURCE_ROOT}/store/metadata/reportauditstore.cpp
        ${PMG_QML_SOURCE_ROOT}/store/metadata/reportauditstore.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/reportpagestate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/reportpagestate.h

        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/backendverifier.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/backendverifier.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/backendverificationtypes.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/store/backendverificationstore.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/store/backendverificationstore.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/store/backendverificationrepository.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/store/backendverificationrepository.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/ui/backendverificationtask.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/ui/backendverificationtask.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/models/backendverificationmodel.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/models/backendverificationmodel.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/report/backendverificationexport.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/report/backendverificationexport.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/backendverificationstate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/backendverificationstate.h

        ${PMG_QML_SOURCE_ROOT}/simulation/models/simu61850model.h
        ${PMG_QML_SOURCE_ROOT}/simulation/models/simu61850model.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/simulationpagestate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/simulationpagestate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/qmlpointmatchtransport.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/qmlpointmatchtransport.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/stationremotecheckdata.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/stationremotecheckengine.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/core/stationremotecheckengine.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/store/stationremotecheckrepository.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/store/stationremotecheckrepository.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/models/stationremotetablemodel.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/stationremotecheck/models/stationremotetablemodel.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/common/core/pointmatchtransport.h
        ${PMG_QML_SOURCE_ROOT}/pointmatch/common/core/ptmverifier.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/common/core/ptmverifier.h
        ${PMG_QML_SOURCE_ROOT}/store/configuration/pointmatchconfigstore.cpp
        ${PMG_QML_SOURCE_ROOT}/logging/logcategories.cpp

        ${PMG_QML_SOURCE_ROOT}/ui/qml/networkpagestate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/networkpagestate.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/receivernetworkhelper.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/receivernetworkhelper.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/qmlnetworkoperation.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/qmlnetworkoperation.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/iec61850dualnetworkpolicy.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/iec61850dualnetworkpolicy.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/iec61850networkvalidation.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/iec61850networkvalidation.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/iec61850receiverconfig.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/iec61850receiverconfig.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/iec61850timesyncconfig.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/iec61850timesyncconfig.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/receivernetworkplan.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/receivernetworkplan.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/managednetworktransaction.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/managednetworktransaction.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/managednetworkrecovery.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/managednetworkrecovery.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/networkinterfacequery.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/networkinterfacequery.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/networkdhcpconfiguration.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/common/networkdhcpconfiguration.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/network/linux/linuxreceivernetworkexecutor.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/linux/linuxreceivernetworkexecutor.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/network/linux/linuxnetworkresourcecodec.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/linux/linuxnetworkresourcecodec.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/network/windows/windowsnetworkbroker.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/windows/windowsnetworkbroker.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/network/windows/windowsreceivernetworkexecutor.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/windows/windowsreceivernetworkexecutor.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/network/windows/windowsnetworkresourcepolicy.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/windows/windowsnetworkresourcepolicy.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/network/windows/windowsnetworkrows.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/windows/windowsnetworkrows.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/network/windows/windowsnetworkstate.h
        ${PMG_QML_SOURCE_ROOT}/platform/network/windows/windowsnetworkstate.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/privilege/privilegedsockettransfer.h
        ${PMG_QML_SOURCE_ROOT}/platform/privilege/privilegedsockettransfer.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/privilege/privilegedprocesslauncher.h
        ${PMG_QML_SOURCE_ROOT}/platform/privilege/privilegedprocesslauncher.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/timesync/iec61850timesyncservice.h
        ${PMG_QML_SOURCE_ROOT}/platform/timesync/iec61850timesyncservice.cpp
        ${PMG_QML_SOURCE_ROOT}/platform/timesync/continuoussntprunner.h
        ${PMG_QML_SOURCE_ROOT}/platform/timesync/continuoussntprunner.cpp
        ${PMG_QML_SOURCE_ROOT}/store/configuration/channelconfigstore.h
        ${PMG_QML_SOURCE_ROOT}/store/configuration/channelconfigstore.cpp
        ${PMG_QML_SOURCE_ROOT}/store/configuration/channelconfigrepository.h
        ${PMG_QML_SOURCE_ROOT}/store/configuration/channelconfigrepository.cpp

        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/menu.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/menuitem.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/menuseparator.qml
        ${PMG_QML_SOURCE_ROOT}/ui/qml/filecheckpanel.qml
        ${PMG_QML_SOURCE_ROOT}/ui/qml/coherencepanel.qml
        ${PMG_QML_SOURCE_ROOT}/ui/qml/validationpagestate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/validationpagestate.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/validationtask.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/validationtask.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/coherencecheckworker.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/coherencecheckworker.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/filevalidationworker.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/filevalidationworker.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/validatormanager.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/validatormanager.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/scdvalidator.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/scdvalidator.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/rcdvalidator.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/rcdvalidator.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/mappingvalidator.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/mappingvalidator.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/pointtablevalidator.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/pointtablevalidator.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/cimevalidator.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/cimevalidator.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/signalreferencecheck.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/signalreferencecheck.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/validationstate.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/validate/validationstate.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/matching/powerdictmanager.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/matching/powerpointenginepro.cpp

        ${PMG_QML_SOURCE_ROOT}/ui/qml/importpagestate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/importpagestate.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/projectcreationtask.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/projectcreationtask.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/engineeringimporttask.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/engineeringimporttask.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/scdwriteworker.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/scdwriteworker.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/rcdimportworker.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/rcdimportworker.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/excelimportworker.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/excelimportworker.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/rcdpointtablepreview.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/masterpointtablepreview.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/mapping/mappingrebuild.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/matching/refmatcher.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/matching/gatewaynetworkpolicy.cpp
        ${PMG_QML_SOURCE_ROOT}/store/pointdata/iedstore.cpp
        ${PMG_QML_SOURCE_ROOT}/store/pointdata/mappingstore.cpp
        ${PMG_QML_SOURCE_ROOT}/store/configuration/pointtableimportconfigstore.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/cimeimporttask.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/cimeimporttask.cpp
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/cimeimportworker.h
        ${PMG_QML_SOURCE_ROOT}/projectdata/import/cimeimportworker.cpp
        ${PMG_QML_SOURCE_ROOT}/store/metadata/projectoverviewreader.h
        ${PMG_QML_SOURCE_ROOT}/store/metadata/projectoverviewreader.cpp
        ${PMG_QML_SOURCE_ROOT}/store/metadata/projectstore.cpp
        ${PMG_QML_SOURCE_ROOT}/store/pointdata/pointtablestore.cpp
        ${PMG_QML_SOURCE_ROOT}/pointmatch/common/core/projectmode.cpp
        ${PMG_QML_SOURCE_ROOT}/store/pointdata/filecontentreader.h
        ${PMG_QML_SOURCE_ROOT}/store/pointdata/filecontentreader.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/filecontentstate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/filecontentstate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/workflowstate.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/workflowstate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/quickwindowchrome.h
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/quickwindowchrome.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/windowchrome.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/spinbox.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/scrollbar.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/checkbox.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/qmldir
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/button.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/field.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/combo.qml
        ${PMG_QML_SOURCE_ROOT}/ui/widgets/qml/tab.qml
        ${PMG_QML_SOURCE_ROOT}/ui/qml/workflow.qrc)
    if(WIN32)
        target_sources(${target} PRIVATE
        ${PMG_QML_SOURCE_ROOT}/store/metadata/accountrepository.cpp
        ${PMG_QML_SOURCE_ROOT}/store/metadata/accountrepository.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/accountstate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/accountstate.h ${PMG_QML_SOURCE_ROOT}/platform/network/windows/windowsnetworkinterfacequery.cpp)
        target_link_libraries(${target} PRIVATE iphlpapi ws2_32 advapi32 shell32 psapi dwmapi user32)
    else()
        target_sources(${target} PRIVATE
        ${PMG_QML_SOURCE_ROOT}/store/metadata/accountrepository.cpp
        ${PMG_QML_SOURCE_ROOT}/store/metadata/accountrepository.h
        ${PMG_QML_SOURCE_ROOT}/ui/qml/accountstate.cpp
        ${PMG_QML_SOURCE_ROOT}/ui/qml/accountstate.h ${PMG_QML_SOURCE_ROOT}/platform/network/linux/linuxnetworkinterfacequery.cpp)
    endif()
    target_link_libraries(${target} PRIVATE Qt6::GuiPrivate PowerComm::Logging PowerComm::IEC104 PowerComm::IEC61850Server PowerComm::TimeSync)
    target_include_directories(${target} PRIVATE ${PMG_QML_SOURCE_ROOT} ${PMG_QML_POWERCOMM_INCLUDE_DIR})
    target_compile_features(${target} PRIVATE cxx_std_17)
    target_compile_definitions(${target} PRIVATE POINTMATCH_ENABLE_TEST_SECURITY=$<BOOL:${POINTMATCH_ENABLE_TEST_SECURITY}>)
    target_link_libraries(${target} PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::Svg Qt6::Sql Qt6::Concurrent Qt6::QuickDialogs2 PowerComm::Data QXlsx::QXlsx)
    set_target_properties(${target} PROPERTIES AUTOMOC ON AUTORCC ON)
    if(MSVC)
        target_compile_options(${target} PRIVATE /utf-8)
    endif()
endfunction()
