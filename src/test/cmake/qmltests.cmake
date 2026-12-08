# Shared by the independent Qt 6 tests and the Qt 6 application with BUILD_TESTING.
add_executable(pmg_qmlapplicationicon_test
    ${PMG_QML_APPLICATION_SOURCES}
    ${PMG_SOURCE_ROOT}/test/ui/qmlapplicationicontest.cpp)
target_compile_definitions(pmg_qmlapplicationicon_test PRIVATE PMG_PRODUCT_VERSION="test")
pmg_add_qml_workflow(pmg_qmlapplicationicon_test)
target_link_libraries(pmg_qmlapplicationicon_test PRIVATE Qt6::Test)
add_test(NAME qmlapplicationicon COMMAND pmg_qmlapplicationicon_test)
set_tests_properties(qmlapplicationicon PROPERTIES TIMEOUT 60 LABELS "ui;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")

add_executable(pmg_qmltablecopy_test ${PMG_SOURCE_ROOT}/test/ui/qmltablecopytest.cpp)
pmg_add_qml_workflow(pmg_qmltablecopy_test)
target_link_libraries(pmg_qmltablecopy_test PRIVATE Qt6::Test)
add_test(NAME qmltablecopy COMMAND pmg_qmltablecopy_test)
set_tests_properties(qmltablecopy PROPERTIES TIMEOUT 60 LABELS "ui;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")

add_executable(pmg_qmlshell_test ${PMG_SOURCE_ROOT}/test/ui/qmlshelltest.cpp)
pmg_add_qml_workflow(pmg_qmlshell_test)
target_link_libraries(pmg_qmlshell_test PRIVATE Qt6::Test)
add_test(NAME qmlshell COMMAND pmg_qmlshell_test)
add_test(NAME qmlwindowcontrols COMMAND pmg_qmlshell_test windowControls)
set_tests_properties(qmlwindowcontrols PROPERTIES TIMEOUT 60 LABELS "ui;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")
if(WIN32)
    add_test(NAME qmlwindownativecontrols COMMAND pmg_qmlshell_test windowControls)
    set_tests_properties(qmlwindownativecontrols PROPERTIES TIMEOUT 60 LABELS "ui;qml;qt6;windows"
        ENVIRONMENT "QT_QPA_PLATFORM=windows;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")
endif()
add_test(NAME qmlworkflowstatus COMMAND pmg_qmlshell_test communicationStatusFollowsPage)
set_tests_properties(qmlworkflowstatus PROPERTIES TIMEOUT 30 LABELS "ui;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")
set_tests_properties(qmlshell PROPERTIES TIMEOUT 60 LABELS "ui;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")

add_executable(pmg_documentationstate_test
    ${PMG_SOURCE_ROOT}/test/ui/documentationstatetest.cpp
    ${PMG_SOURCE_ROOT}/ui/qml/states/documentationstate.h
    ${PMG_SOURCE_ROOT}/ui/qml/states/documentationstate.cpp
    ${PMG_SOURCE_ROOT}/ui/qml/workflow.qrc)
target_include_directories(pmg_documentationstate_test PRIVATE ${PMG_SOURCE_ROOT})
target_link_libraries(pmg_documentationstate_test PRIVATE Qt6::Core Qt6::Gui Qt6::Test)
target_compile_features(pmg_documentationstate_test PRIVATE cxx_std_17)
set_target_properties(pmg_documentationstate_test PROPERTIES AUTOMOC ON AUTORCC ON)

add_test(NAME documentationstate COMMAND pmg_documentationstate_test)
set_tests_properties(documentationstate PROPERTIES TIMEOUT 30 LABELS "ui;help;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(pmg_documentationnavigation_test
    ${PMG_SOURCE_ROOT}/test/ui/documentationnavigationtest.cpp)
pmg_add_qml_workflow(pmg_documentationnavigation_test)
target_link_libraries(pmg_documentationnavigation_test PRIVATE Qt6::Test)
add_test(NAME documentationnavigation COMMAND pmg_documentationnavigation_test)
add_test(NAME qmldocumentwindowcontrols COMMAND pmg_documentationnavigation_test helpWithoutProject)
set_tests_properties(qmldocumentwindowcontrols PROPERTIES TIMEOUT 60 LABELS "ui;help;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")
set_tests_properties(documentationnavigation PROPERTIES TIMEOUT 90 LABELS "ui;help;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")

add_executable(pmg_markdowndocumentstyle_test
    ${PMG_SOURCE_ROOT}/test/ui/markdowndocumentstyletest.cpp
    ${PMG_SOURCE_ROOT}/ui/widgets/markdowndocumentstyle.h
    ${PMG_SOURCE_ROOT}/ui/widgets/markdowndocumentstyle.cpp)
target_include_directories(pmg_markdowndocumentstyle_test PRIVATE ${PMG_SOURCE_ROOT})
target_link_libraries(pmg_markdowndocumentstyle_test PRIVATE Qt6::Quick Qt6::Test)
target_compile_features(pmg_markdowndocumentstyle_test PRIVATE cxx_std_17)
set_target_properties(pmg_markdowndocumentstyle_test PROPERTIES AUTOMOC ON)

add_test(NAME markdowndocumentstyle COMMAND pmg_markdowndocumentstyle_test)
set_tests_properties(markdowndocumentstyle PROPERTIES TIMEOUT 30 LABELS "ui;help;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")

# Reuse the existing Store behavioral regression with the new Qt major version.
add_executable(pmg_qt6pointtablestore_test
    ${PMG_SOURCE_ROOT}/test/store/pointtablestoretest.cpp)
target_include_directories(pmg_qt6pointtablestore_test PRIVATE
    ${PMG_SOURCE_ROOT} ${PMG_QML_POWERCOMM_INCLUDE_DIR})
target_link_libraries(pmg_qt6pointtablestore_test PRIVATE pmg_point_table_store)
target_compile_features(pmg_qt6pointtablestore_test PRIVATE cxx_std_17)

add_test(NAME qt6pointtablestore COMMAND pmg_qt6pointtablestore_test)
set_tests_properties(qt6pointtablestore PROPERTIES TIMEOUT 30 LABELS "store;qt6")

add_executable(pmg_qmlengineeringimport_test ${PMG_SOURCE_ROOT}/test/projectdata/qmlengineeringimporttest.cpp)
pmg_add_qml_workflow(pmg_qmlengineeringimport_test)
target_link_libraries(pmg_qmlengineeringimport_test PRIVATE Qt6::Test QXlsx::QXlsx)
add_test(NAME qmlengineeringimport COMMAND pmg_qmlengineeringimport_test)
set_tests_properties(qmlengineeringimport PROPERTIES TIMEOUT 120 LABELS "projectdata;import;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")

# Run the dependency's real BIFF8 fixture without duplicating its parser or binary sample.
add_executable(pmg_qt6legacyxls_test ${PMG_QML_POWERCOMM_SOURCE_DIR}/tests/data/testxlsxparser.cpp)
target_link_libraries(pmg_qt6legacyxls_test PRIVATE Qt6::Test PowerComm::Data QXlsx::QXlsx)
target_compile_features(pmg_qt6legacyxls_test PRIVATE cxx_std_17)

set_target_properties(pmg_qt6legacyxls_test PROPERTIES AUTOMOC ON)
add_test(NAME qt6legacyxls COMMAND pmg_qt6legacyxls_test parsesLegacyWorkbookWithFormattingOnlyMerge)
set_tests_properties(qt6legacyxls PROPERTIES TIMEOUT 30 LABELS "projectdata;import;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(pmg_qmlvalidation_test ${PMG_SOURCE_ROOT}/test/projectdata/qmlvalidationtest.cpp)
pmg_add_qml_workflow(pmg_qmlvalidation_test)
target_link_libraries(pmg_qmlvalidation_test PRIVATE Qt6::Test QXlsx::QXlsx)
add_test(NAME qmlvalidation COMMAND pmg_qmlvalidation_test)
set_tests_properties(qmlvalidation PROPERTIES TIMEOUT 120 LABELS "projectdata;validation;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")

# Existing reference/type/name rules also execute unchanged with the Qt 6 toolchain.
add_executable(pmg_qt6coherence_test ${PMG_SOURCE_ROOT}/test/projectdata/coherencecheckworkertest.cpp)
pmg_add_qml_workflow(pmg_qt6coherence_test)
add_test(NAME qt6coherence COMMAND pmg_qt6coherence_test)
set_tests_properties(qt6coherence PROPERTIES TIMEOUT 60 LABELS "projectdata;validation;qt6")

add_executable(pmg_qmlnetwork_test ${PMG_SOURCE_ROOT}/test/ui/qmlnetworktest.cpp)
target_sources(pmg_qmlnetwork_test PRIVATE ${PMG_SOURCE_ROOT}/test/ui/networktestfixture.h)
pmg_add_qml_workflow(pmg_qmlnetwork_test)
target_link_libraries(pmg_qmlnetwork_test PRIVATE Qt6::Test QXlsx::QXlsx)
add_test(NAME qmlnetwork COMMAND pmg_qmlnetwork_test)
add_test(NAME qmlmmsdiagnostics COMMAND pmg_qmlnetwork_test
    modeSpecificNetwork channelRemovalRejectsRunningServer)
set_tests_properties(qmlmmsdiagnostics PROPERTIES TIMEOUT 120 LABELS "ui;network;communication;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")
set_tests_properties(qmlnetwork PROPERTIES TIMEOUT 240 LABELS "ui;network;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")

add_executable(pmg_networkdevicestate_test ${PMG_SOURCE_ROOT}/test/ui/networkdevicestatetest.cpp)
pmg_add_qml_workflow(pmg_networkdevicestate_test)
target_link_libraries(pmg_networkdevicestate_test PRIVATE Qt6::Test QXlsx::QXlsx)
add_test(NAME networkdevicestate COMMAND pmg_networkdevicestate_test)
set_tests_properties(networkdevicestate PROPERTIES TIMEOUT 120 LABELS "ui;network;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")

add_executable(pmg_qmlnetworkinput_test ${PMG_SOURCE_ROOT}/test/ui/qmlnetworkinputtest.cpp)
target_sources(pmg_qmlnetworkinput_test PRIVATE ${PMG_SOURCE_ROOT}/test/ui/networktestfixture.h)
pmg_add_qml_workflow(pmg_qmlnetworkinput_test)
target_link_libraries(pmg_qmlnetworkinput_test PRIVATE Qt6::Test QXlsx::QXlsx)
add_test(NAME qmlnetworkinput COMMAND pmg_qmlnetworkinput_test)
add_test(NAME qmlnetworkdataflow COMMAND pmg_qmlnetworkinput_test --dataflow)
add_test(NAME qmlnetworkdeviceinteraction COMMAND pmg_qmlnetworkinput_test --device-interaction)
add_test(NAME qmlnetworkcardinteraction COMMAND pmg_qmlnetworkinput_test masterCardPopupSurvivesAddressCommit)
set_tests_properties(qmlnetworkdataflow qmlnetworkdeviceinteraction qmlnetworkcardinteraction PROPERTIES TIMEOUT 60 LABELS "ui;network;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")
add_test(NAME qmlsimulationupdates COMMAND pmg_qmlnetworkinput_test monitorUpdatesReuseCellsAndBayNotifications)
set_tests_properties(qmlsimulationupdates PROPERTIES TIMEOUT 60 LABELS "ui;simulation;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")
set_tests_properties(qmlnetworkinput PROPERTIES TIMEOUT 240 LABELS "ui;network;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")

add_executable(pmg_qmlsimulation_test ${PMG_SOURCE_ROOT}/test/ui/qmlsimulationtest.cpp)
pmg_add_qml_workflow(pmg_qmlsimulation_test)
target_link_libraries(pmg_qmlsimulation_test PRIVATE Qt6::Test QXlsx::QXlsx)
add_test(NAME qmlsimulation COMMAND pmg_qmlsimulation_test --workflow --part1)
add_test(NAME qmlsimulationcontinuation COMMAND pmg_qmlsimulation_test --workflow --part2)
add_test(NAME qmlsimulationpersistence COMMAND pmg_qmlsimulation_test --persistence)
set_tests_properties(qmlsimulation qmlsimulationcontinuation qmlsimulationpersistence PROPERTIES TIMEOUT 120 LABELS "ui;simulation;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")
foreach(point_type RANGE 1 4)
    add_test(NAME qmlsimulationvalues${point_type} COMMAND pmg_qmlsimulation_test --values)
    set_tests_properties(qmlsimulationvalues${point_type} PROPERTIES TIMEOUT 120 LABELS "ui;simulation;qml;qt6"
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1;PMG_SIMULATION_VALUE_TYPE=${point_type}")
endforeach()

add_executable(pmg_stationremotecheckengine_test ${PMG_SOURCE_ROOT}/test/pointmatch/stationremotecheckenginetest.cpp)
add_executable(pmg_stationremoteauto_test ${PMG_SOURCE_ROOT}/test/ui/stationremoteautotest.cpp)
pmg_add_qml_workflow(pmg_stationremoteauto_test)
target_link_libraries(pmg_stationremoteauto_test PRIVATE Qt6::Test QXlsx::QXlsx)
add_test(NAME stationremoteauto COMMAND pmg_stationremoteauto_test
    startHintListsAllMissingConnections
    tableColumnsKeepExecutionTimeAndOmitIoa liveValuesResetOnConnectionAndIgnoreInterrogation liveSimulatedValuesFollowSuccessfulUpdate simulatedDisplayDoesNotFollowDifferentReference availabilitySeparatesMappingConditionsFromResults
    automaticColumnKeepsLocalResultSeparateFromBackend executionTimeUsesStageCompletion
    searchMatchesNamesAndReferencesOnly prepareKeepsMasterRowsAndRejectsAmbiguity
    compositeDefaultsToFirstSourceMemberAndPersistsSelection invalidFirstChildDoesNotFallBack
    childRouteAcceptsCompatibleStateLeaf childTaskFreezesTargetAndRequiresActualOutput
    interrogationDataDoesNotAffectAutomaticCycle lateInitializationCannotSatisfyAction
    cycleBackendRequiresBothEdgesInOrder unchangedInitializationLogCannotReplaceReset strictAutomaticChecksSourceTimeAndCoverage
    cycleSummaryCannotOverwriteActionFailureWithResetPass cycleSummaryUsesFrozenSequenceVersion automaticColumnSummarizesAllStages
    automaticColumnTracksCurrentStage automaticDisplayPreservesFrozenReasonsAndExecutionEvidence otherModesCannotDispatchStationAutomaticTasks
    incrementalProjectionPreservesEvidenceAndMappingErrors
    executionProgressTracksSettledPoints
    outputCycleInitializesAllAndWaitsForBothEdges outputCycleConvertsInvertedInputsAndKeepsChannels
    pauseResumeDoesNotResendAndStopSettlesRequest finishSendingWaitsForUpdateAndFeedback
    resetUpdateFailureStopsBeforeNextPoint finalStateDoesNotTriggerInterrogation
    finishDuringResetDelayPreservesMinimumInterval finishDuringInitializationDoesNotWaitForInterval
    finishSendingBeforeDispatchDoesNotSend rejectedUpdatesAndInvalidInput)
add_test(NAME stationremoteautoworkflow COMMAND pmg_stationremoteauto_test
    automaticWorkflowRequiresCurrentLogAndPreservesUnmapped offlinePointStaysBlockedForCompletedRun endButtonFinishesCaptureAndAllowsCurrentLog strictAutomaticSettingFreezesAndReports
    followCurrentPointTracksOnlyActionAndReset followCurrentPointRespectsSwitchAndFilter
    statusNotificationsDoNotResetAutomaticTable
    clearDisplayPreservesEvidenceAndFilters intervalSettingsPersistAndRemainFrozenDuringExecution
    combinedImportFailureCannotKeepOldVerifiedConclusion deferredLogCanBeContinuedAfterReopeningProject
    missingAndDuplicateBackendEventsCannotPass missingBothEdgesCannotPassWithoutInterrogation
    failedResultSaveProtectsProjectAndRetryDoesNotSend disconnectWhileFinishingRemainsInterrupted
    failedResultSaveAfterEndingRemainsInterrupted destructionPersistsUnknownRequestWithoutResending
    stopDuringTaskCreationNeverDispatches stopAllServicesSettlesAutomaticTask connectionBadgesFollowEnabledChannels)
set_tests_properties(stationremoteauto stationremoteautoworkflow PROPERTIES TIMEOUT 60 LABELS "pointmatch;ui;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")
add_executable(pmg_stationautopersistence_test ${PMG_SOURCE_ROOT}/test/ui/stationautopersistencetest.cpp)
pmg_add_qml_workflow(pmg_stationautopersistence_test)
target_link_libraries(pmg_stationautopersistence_test PRIVATE Qt6::Test QXlsx::QXlsx)
add_test(NAME stationautopersistence COMMAND pmg_stationautopersistence_test)
set_tests_properties(stationautopersistence PROPERTIES TIMEOUT 60 LABELS "pointmatch;ui;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")
add_test(NAME stationbackendlogworkflow COMMAND pmg_stationremoteauto_test
    logImportSummaryHandlesTimeRanges backendNextActionAndLogContext
    statusBarProgressAndSingleRowToolbar unifiedQmlAndSmallWindow)
add_test(NAME stationbackendlogparameters COMMAND pmg_stationremoteauto_test backendLogParametersRejectIncompleteInput)
add_test(NAME stationautoreacceptance COMMAND pmg_stationremoteauto_test automaticVersionReacceptance)
set_tests_properties(stationbackendlogworkflow stationbackendlogparameters stationautoreacceptance PROPERTIES TIMEOUT 60 LABELS "pointmatch;ui;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")
add_test(NAME stationremotecommunication COMMAND pmg_stationremoteauto_test
    sourceClockMismatchIsNotReportedAsMissingFeedback freshFeedbackCanFollowEarlierMatchingTimestamp
    interrogationCannotSatisfyActionFeedback
    disconnectedTransportCannotStartOrDispatch communicationLossDuringTaskCreationNeverDispatches
    stationReceiverLossStopsAndRestartBeginsAtInitialization delayedInterruptedUpdateIsRecordedAndBlocksUnsafeRestart)
set_tests_properties(stationremotecommunication PROPERTIES TIMEOUT 60 LABELS "pointmatch;communication;ui;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")
add_test(NAME stationreceiverhint COMMAND pmg_stationremoteauto_test startTooltipTracksEachStationMmsReceiver)
set_tests_properties(stationreceiverhint PROPERTIES TIMEOUT 30 LABELS "pointmatch;communication;ui;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")
add_test(NAME stationtargethint COMMAND pmg_stationremoteauto_test startRequiresAtLeastOneReadableTarget)
set_tests_properties(stationtargethint PROPERTIES TIMEOUT 30 LABELS "pointmatch;communication;ui;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")
pmg_add_qml_workflow(pmg_stationremotecheckengine_test)
target_link_libraries(pmg_stationremotecheckengine_test PRIVATE Qt6::Test)
add_test(NAME stationremotecheckengine COMMAND pmg_stationremotecheckengine_test)
set_tests_properties(stationremotecheckengine PROPERTIES TIMEOUT 60 LABELS "pointmatch;performance;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")

add_executable(pmg_qmlbackendverification_test ${PMG_SOURCE_ROOT}/test/ui/qmlbackendverificationtest.cpp)
pmg_add_qml_workflow(pmg_qmlbackendverification_test)
target_link_libraries(pmg_qmlbackendverification_test PRIVATE Qt6::Test QXlsx::QXlsx)
add_test(NAME qmlbackendverification COMMAND pmg_qmlbackendverification_test)
set_tests_properties(qmlbackendverification PROPERTIES TIMEOUT 120 LABELS "ui;backend;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")

add_executable(pmg_qmlreport_test ${PMG_SOURCE_ROOT}/test/ui/qmlreporttest.cpp)
pmg_add_qml_workflow(pmg_qmlreport_test)
target_link_libraries(pmg_qmlreport_test PRIVATE Qt6::Test)
add_test(NAME qmlreport COMMAND pmg_qmlreport_test)
set_tests_properties(qmlreport PROPERTIES TIMEOUT 120 LABELS "ui;report;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")

add_executable(pmg_qmlprojectmanagement_test ${PMG_SOURCE_ROOT}/test/ui/qmlprojectmanagementtest.cpp)
pmg_add_qml_workflow(pmg_qmlprojectmanagement_test)
target_link_libraries(pmg_qmlprojectmanagement_test PRIVATE Qt6::Test)
target_compile_definitions(pmg_qmlprojectmanagement_test PRIVATE PMG_PROJECT_SCHEMA="${PMG_SOURCE_ROOT}/../database/projectschema.sql")
add_test(NAME qmlprojectmanagement COMMAND pmg_qmlprojectmanagement_test)
set_tests_properties(qmlprojectmanagement PROPERTIES TIMEOUT 120 LABELS "ui;project;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")

add_executable(pmg_qmlfilecontent_test ${PMG_SOURCE_ROOT}/test/ui/qmlfilecontenttest.cpp)
pmg_add_qml_workflow(pmg_qmlfilecontent_test)
target_link_libraries(pmg_qmlfilecontent_test PRIVATE Qt6::Test QXlsx::QXlsx)
add_test(NAME qmlfilecontent COMMAND pmg_qmlfilecontent_test)
add_test(NAME qmlfilecontentwindowcontrols COMMAND pmg_qmlfilecontent_test qmlTitleBarClosesEachFileType)
set_tests_properties(qmlfilecontentwindowcontrols PROPERTIES TIMEOUT 60 LABELS "ui;import;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")
set_tests_properties(qmlfilecontent PROPERTIES TIMEOUT 120 LABELS "ui;import;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")

add_executable(pmg_qmlmastercommand_test ${PMG_SOURCE_ROOT}/test/ui/qmlmastercommandtest.cpp)
pmg_add_qml_workflow(pmg_qmlmastercommand_test)
target_link_libraries(pmg_qmlmastercommand_test PRIVATE Qt6::Test)
add_test(NAME qmlmastercommand COMMAND pmg_qmlmastercommand_test)
set_tests_properties(qmlmastercommand PROPERTIES TIMEOUT 60 LABELS "ui;network;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")

add_executable(pmg_qmllogging_test ${PMG_SOURCE_ROOT}/test/ui/qmlloggingtest.cpp)
pmg_add_qml_workflow(pmg_qmllogging_test)
target_link_libraries(pmg_qmllogging_test PRIVATE Qt6::Test)
add_test(NAME qmllogging COMMAND pmg_qmllogging_test)
set_tests_properties(qmllogging PROPERTIES TIMEOUT 60 LABELS "logging;ui;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")

add_executable(pmg_qmllogexport_test ${PMG_SOURCE_ROOT}/test/ui/qmllogexporttest.cpp)
pmg_add_qml_workflow(pmg_qmllogexport_test)
target_link_libraries(pmg_qmllogexport_test PRIVATE Qt6::Test)
add_test(NAME qmllogexport COMMAND pmg_qmllogexport_test)
set_tests_properties(qmllogexport PROPERTIES TIMEOUT 60 LABELS "logging;ui;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")

add_executable(pmg_qmlaccount_test ${PMG_SOURCE_ROOT}/test/ui/qmlaccounttest.cpp)
pmg_add_qml_workflow(pmg_qmlaccount_test)
target_link_libraries(pmg_qmlaccount_test PRIVATE Qt6::Test)
add_test(NAME qmlaccount COMMAND pmg_qmlaccount_test)
set_tests_properties(qmlaccount PROPERTIES TIMEOUT 300 LABELS "security;ui;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")

# Reuse the production probe without building the application or protocol adapters.
add_executable(pmg_qt6performance_test
    ${PMG_SOURCE_ROOT}/test/logging/qt6performancetest.cpp
    ${PMG_QML_PERFORMANCE_SOURCES}
    ${PMG_SOURCE_ROOT}/logging/logconfiguration.cpp
    ${PMG_SOURCE_ROOT}/logging/logcategories.cpp)
target_include_directories(pmg_qt6performance_test PRIVATE ${PMG_SOURCE_ROOT})
target_compile_features(pmg_qt6performance_test PRIVATE cxx_std_17)
target_link_libraries(pmg_qt6performance_test PRIVATE Qt6::Core Qt6::Test PowerComm::Logging)


set_target_properties(pmg_qt6performance_test PROPERTIES AUTOMOC ON)
add_test(NAME qt6performance COMMAND pmg_qt6performance_test)
set_tests_properties(qt6performance PROPERTIES TIMEOUT 30 LABELS "logging;performance;qt6")

# Pure Qt Quick window integration; no production application is built or launched.
add_executable(pmg_qmlwindowchrome_test
    ${PMG_SOURCE_ROOT}/test/ui/quickwindowchrometest.cpp
    ${PMG_SOURCE_ROOT}/ui/widgets/quickwindowchrome.cpp
    ${PMG_SOURCE_ROOT}/ui/widgets/quickwindowchrome.h)
target_include_directories(pmg_qmlwindowchrome_test PRIVATE ${PMG_SOURCE_ROOT})
target_link_libraries(pmg_qmlwindowchrome_test PRIVATE Qt6::Quick Qt6::Test)
target_compile_features(pmg_qmlwindowchrome_test PRIVATE cxx_std_17)
set_target_properties(pmg_qmlwindowchrome_test PROPERTIES AUTOMOC ON)


add_test(NAME qmlwindowchrome COMMAND pmg_qmlwindowchrome_test)
set_tests_properties(qmlwindowchrome PROPERTIES TIMEOUT 60 LABELS "ui;qml;qt6"
    ENVIRONMENT "QT_QUICK_BACKEND=software")
set_property(TEST qmlwindowchrome APPEND PROPERTY ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(pmg_qmlpointmatchmodes_test ${PMG_SOURCE_ROOT}/test/ui/qmlpointmatchmodestest.cpp)
pmg_add_qml_workflow(pmg_qmlpointmatchmodes_test)
target_link_libraries(pmg_qmlpointmatchmodes_test PRIVATE Qt6::Test)
add_test(NAME qmlpointmatchmodes COMMAND pmg_qmlpointmatchmodes_test
    availabilitySurvivesReadinessChanges preAcceptanceAvailabilityDoesNotRequireMappings
    closingDuringPointMatch masterStartHintsAndDisabledTooltip masterInitializationPersistenceAndReport
    masterIncompleteSchemaDoesNotShowCandidateRows masterReferencesIncludeUnmappedAndUnknownPoints
    masterFreshRunClearsRowsAndReloadsCounters masterCompositeChildBindingUsesItsOwnIoa
    masterDisconnectWaitsForReceiptAndPersistsInterrupted masterShutdownSettlesAtomicUpdateBeforeFinishing
    masterBeginFailureRequiresFreshStart masterOverflowWriteFailurePreservesEveryRecord manualMixedBatchValuesAndHistory)
add_test(NAME qmlpointmatchmodesmapping COMMAND pmg_qmlpointmatchmodes_test
    sequenceCountsTrackLatestPointUpdate sequenceClearDisplayPreservesHistory readinessFailedValueAndStopSettlement
    persistenceFailurePreventsDispatchAndRecovers masterWriteFailureRetainsRunAndAllowsRetry
    sequenceChildChoicesKeepPointOrderAndSelection sequenceBatchFreezesChildAndSeparatesTargetCoverage
    mergedSelectionAndOffsetAreDurable failedAuditKeepsUnknownAndReadIsNonMutating
    duplicateAddressesAndLargeFilteredModel exceptionCountersFilterDisplayOnly masterExceptionCountsExcludePausedSamples
    preAcceptanceExceptionsFilterDisplayOnly preAcceptanceClearDisplayRejectsFailedSave)
add_test(NAME qmlpointmatchmodesworkbench COMMAND pmg_qmlpointmatchmodes_test
    modeColumnVisibility masterStatusCellFollowsForwardingResult masterFollowReceivedPoint
    masterTableFollowsRowsWithinViewport tableScrollBarsAcceptMouseInput)
add_test(NAME qmlpointmatchmodesworkflow COMMAND pmg_qmlpointmatchmodes_test
    sequenceWorkbenchLayoutAndActions
    masterActionLayoutAndSavedReport masterStatisticsAndConnectionBadge masterChannelStopServicesWaitsForReceipt
    reportEntryFollowsMode pagesAndModeChannels)
set_tests_properties(qmlpointmatchmodes qmlpointmatchmodesmapping qmlpointmatchmodesworkbench qmlpointmatchmodesworkflow
    PROPERTIES TIMEOUT 120 LABELS "ui;pointmatch;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")
add_test(NAME qmlpointmatchstarthints COMMAND pmg_qmlpointmatchmodes_test modeStartHintsFollowRequiredProtocols)
if(POINTMATCH_ENABLE_TEST_SECURITY)
    add_test(NAME qmlstartauthorization COMMAND pmg_qmlpointmatchmodes_test startAuthorizationLocksModeButtons)
    set_tests_properties(qmlstartauthorization PROPERTIES TIMEOUT 90 LABELS "security;ui;pointmatch;qt6"
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")
endif()
add_test(NAME qmlsequencenetworkalias COMMAND pmg_qmlpointmatchmodes_test sequenceNetworkAliasUsesAControl)
add_test(NAME qmlinterruptedmodes COMMAND pmg_qmlpointmatchmodes_test
    interruptedModesPreserveUnknownUntilLateReceipt sequenceReceiverDisconnectEndsIdleBatch
    sequenceTracksNewlyConnectedAndIndividualIed sequenceGateDoesNotMaskOtherIedDisconnect
    sequenceOneOfTwoIedSessionsDisconnects sequenceGateExemptsOnlyItsNetworkLeg)
set_tests_properties(qmlinterruptedmodes PROPERTIES TIMEOUT 60 LABELS "ui;pointmatch;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")
set_tests_properties(qmlsequencenetworkalias PROPERTIES TIMEOUT 60 LABELS "ui;pointmatch;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")
set_tests_properties(qmlpointmatchstarthints PROPERTIES TIMEOUT 60 LABELS "ui;pointmatch;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")
add_executable(pmg_qmlworkbenchlayout_test ${PMG_SOURCE_ROOT}/test/ui/qmlworkbenchlayouttest.cpp)
pmg_add_qml_workflow(pmg_qmlworkbenchlayout_test)
target_link_libraries(pmg_qmlworkbenchlayout_test PRIVATE Qt6::Test)
add_test(NAME qmlsimulationlayout COMMAND pmg_qmlworkbenchlayout_test)
add_test(NAME qmlpointmatchlayoutregression COMMAND pmg_qmlpointmatchmodes_test
    masterActionLayoutAndSavedReport sequenceWorkbenchLayoutAndActions preAcceptanceExceptionsFilterDisplayOnly)
set_tests_properties(qmlsimulationlayout qmlpointmatchlayoutregression PROPERTIES TIMEOUT 120 LABELS "ui;pointmatch;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")

add_executable(pmg_qmlmasterstationtask_test ${PMG_SOURCE_ROOT}/test/ui/qmlmasterstationtasktest.cpp)
pmg_add_qml_workflow(pmg_qmlmasterstationtask_test)
target_link_libraries(pmg_qmlmasterstationtask_test PRIVATE Qt6::Test)
add_test(NAME qmlmasterstationtask COMMAND pmg_qmlmasterstationtask_test)
set_tests_properties(qmlmasterstationtask PROPERTIES TIMEOUT 120 LABELS "ui;pointmatch;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")

add_executable(pmg_qmlbayassignment_test ${PMG_SOURCE_ROOT}/test/ui/qmlbayassignmenttest.cpp)
pmg_add_qml_workflow(pmg_qmlbayassignment_test)
target_link_libraries(pmg_qmlbayassignment_test PRIVATE Qt6::Test)
add_test(NAME qmlbayassignment COMMAND pmg_qmlbayassignment_test)
set_tests_properties(qmlbayassignment PROPERTIES TIMEOUT 120 LABELS "ui;pointmatch;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")

add_executable(pmg_qt6masterstationengine_test
    ${PMG_SOURCE_ROOT}/test/pointmatch/masterstationpointmatchenginetest.cpp
    ${PMG_SOURCE_ROOT}/pointmatch/masterstationpointmatch/core/masterstationpointmatchengine.cpp
    ${PMG_SOURCE_ROOT}/projectdata/matching/gatewaynetworkpolicy.cpp
    ${PMG_SOURCE_ROOT}/pointmatch/common/core/pointmatchtransport.h)
target_include_directories(pmg_qt6masterstationengine_test PRIVATE ${PMG_SOURCE_ROOT} ${PMG_QML_POWERCOMM_INCLUDE_DIR})
target_link_libraries(pmg_qt6masterstationengine_test PRIVATE Qt6::Core)
add_test(NAME qt6masterstationengine COMMAND pmg_qt6masterstationengine_test)

add_executable(pmg_qt6sequenceengine_test
    ${PMG_SOURCE_ROOT}/test/pointmatch/sequenceforwardingenginetest.cpp
    ${PMG_SOURCE_ROOT}/pointmatch/sequenceforwarding/core/sequenceforwardingengine.cpp
    ${PMG_SOURCE_ROOT}/pointmatch/sequenceforwarding/core/sequenceforwarding.cpp
    ${PMG_SOURCE_ROOT}/projectdata/matching/gatewaynetworkpolicy.cpp
    ${PMG_SOURCE_ROOT}/pointmatch/common/core/pointmatchtransport.h)
target_include_directories(pmg_qt6sequenceengine_test PRIVATE ${PMG_SOURCE_ROOT} ${PMG_QML_POWERCOMM_INCLUDE_DIR})
target_link_libraries(pmg_qt6sequenceengine_test PRIVATE Qt6::Core)
add_test(NAME qt6sequenceengine COMMAND pmg_qt6sequenceengine_test --engine)
add_test(NAME qt6sequencepolicy COMMAND pmg_qt6sequenceengine_test --policy)

set_target_properties(pmg_qt6masterstationengine_test pmg_qt6sequenceengine_test PROPERTIES AUTOMOC ON)
target_compile_features(pmg_qt6masterstationengine_test PRIVATE cxx_std_17)
target_compile_features(pmg_qt6sequenceengine_test PRIVATE cxx_std_17)
set_tests_properties(qt6masterstationengine qt6sequenceengine qt6sequencepolicy PROPERTIES TIMEOUT 60 LABELS "pointmatch;qt6")


add_executable(pmg_qmlengineeringworkflow_test ${PMG_SOURCE_ROOT}/test/ui/qmlengineeringworkflowtest.cpp)
pmg_add_qml_workflow(pmg_qmlengineeringworkflow_test)
target_link_libraries(pmg_qmlengineeringworkflow_test PRIVATE Qt6::Test QXlsx::QXlsx)
add_test(NAME qmlengineeringworkflow COMMAND pmg_qmlengineeringworkflow_test)
add_test(NAME qmlauxwindowcontrols COMMAND pmg_qmlengineeringworkflow_test
    mappingWindowControlsAndLifetime fileComparisonWindowControlsAndLifetime)
set_tests_properties(qmlauxwindowcontrols PROPERTIES TIMEOUT 60 LABELS "ui;projectdata;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1;QT_QUICK_CONTROLS_STYLE=Basic")
add_test(NAME qmlacceptancereport COMMAND pmg_qmlengineeringworkflow_test acceptanceReportStandardFieldsAndScopes)
add_test(NAME qmlacceptancereportui COMMAND pmg_qmlengineeringworkflow_test qmlManualCompletionAndValidationExport)
add_test(NAME qmlpreacceptancesoe COMMAND pmg_qmlengineeringworkflow_test
    preAcceptanceSoeCaptureAndReport preAcceptanceSoeWriteRollback preAcceptanceSoeMissingAndInvalidEvidence
    multiChannelPersistenceAndRejection qmlMultiChannelAcceptanceAndNonCurrentDisconnect
    resumePreservesEvidenceAndRejectsOldSamples)
set_tests_properties(qmlpreacceptancesoe PROPERTIES TIMEOUT 90 LABELS "ui;pointmatch;backend;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")
set_tests_properties(qmlacceptancereport qmlacceptancereportui PROPERTIES TIMEOUT 60 LABELS "ui;report;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")
add_test(NAME qmlfilecomparison COMMAND pmg_qmlengineeringworkflow_test
    fileComparisonRejectsInvalidRequest rcdComparisonPreservesAnalogPrecision
    fileComparisonRefreshPreservesSnapshot fileComparisonWindowControlsAndLifetime
    extendedVersionComparison fileDifferenceAndLiteralWorkbook
    versionReacceptanceLifecycle qmlFileComparisonPathFailuresAndFullExport)
set_tests_properties(qmlfilecomparison PROPERTIES TIMEOUT 60 LABELS "ui;projectdata;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")
set_tests_properties(qmlengineeringworkflow PROPERTIES TIMEOUT 120 LABELS "ui;projectdata;pointmatch;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")

add_executable(pmg_qt6schemacontract_test ${PMG_SOURCE_ROOT}/test/store/schemacontracttest.cpp)
pmg_add_qml_workflow(pmg_qt6schemacontract_test)
target_compile_definitions(pmg_qt6schemacontract_test PRIVATE PMG_DATABASE_DIR="${PMG_SOURCE_ROOT}/../database")
add_test(NAME qt6schemacontract COMMAND pmg_qt6schemacontract_test)
set_tests_properties(qt6schemacontract PROPERTIES TIMEOUT 60 LABELS "store;qt6")

add_executable(pmg_qmlworkflownavigation_test ${PMG_SOURCE_ROOT}/test/ui/qmlworkflownavigationtest.cpp)
pmg_add_qml_workflow(pmg_qmlworkflownavigation_test)
target_link_libraries(pmg_qmlworkflownavigation_test PRIVATE Qt6::Test QXlsx::QXlsx)
add_test(NAME qmlworkflownavigation COMMAND pmg_qmlworkflownavigation_test)
set_tests_properties(qmlworkflownavigation PROPERTIES TIMEOUT 90 LABELS "ui;workflow;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")

add_executable(pmg_qmlservicestartupnavigation_test ${PMG_SOURCE_ROOT}/test/ui/qmlservicestartupnavigationtest.cpp)
pmg_add_qml_workflow(pmg_qmlservicestartupnavigation_test)
target_link_libraries(pmg_qmlservicestartupnavigation_test PRIVATE Qt6::Test QXlsx::QXlsx)
add_test(NAME qmlservicestartupnavigation COMMAND pmg_qmlservicestartupnavigation_test)
add_test(NAME qmlstartupbuttoninteraction COMMAND pmg_qmlservicestartupnavigation_test establishButtonStaysDisabledUntilResult)
set_tests_properties(qmlservicestartupnavigation qmlstartupbuttoninteraction PROPERTIES TIMEOUT 90 LABELS "ui;network;workflow;qml;qt6"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")

include(${CMAKE_CURRENT_LIST_DIR}/qt6coretests.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/packagingtests.cmake)

add_executable(pmg_sftptransfer_test
    ${PMG_SOURCE_ROOT}/test/platform/sftptransfertest.cpp
    ${PMG_SOURCE_ROOT}/platform/filetransfer/sftptransfer.cpp
    ${PMG_SOURCE_ROOT}/platform/filetransfer/sftptransfer.h)
set_target_properties(pmg_sftptransfer_test PROPERTIES AUTOMOC ON)
target_include_directories(pmg_sftptransfer_test PRIVATE ${PMG_SOURCE_ROOT})
target_link_libraries(pmg_sftptransfer_test PRIVATE pmg_report_integrity Qt6::Concurrent Qt6::Test)
add_test(NAME sftptransfer COMMAND pmg_sftptransfer_test)
set_tests_properties(sftptransfer PROPERTIES TIMEOUT 30 LABELS "platform;filetransfer;qt6")

# Communication log migration: deterministic rules, bounded snapshots and UI integration.
foreach(test IN ITEMS iec104triage iec61850triage communicationlogsnapshot communicationlogregressions communicationdiagnostics)
    if(test STREQUAL "iec104triage" OR test STREQUAL "iec61850triage")
        set(source simulation/${test}test.cpp)
    elseif(test STREQUAL "communicationdiagnostics")
        set(source ui/communicationdiagnosticstest.cpp)
    else()
        set(source logging/${test}test.cpp)
    endif()
    add_executable(pmg_${test}_test ${PMG_SOURCE_ROOT}/test/${source})
    pmg_add_qml_workflow(pmg_${test}_test)
    target_link_libraries(pmg_${test}_test PRIVATE Qt6::Test)
    add_test(NAME ${test} COMMAND pmg_${test}_test)
    set_tests_properties(${test} PROPERTIES TIMEOUT 90 LABELS "ui;communication;qt6"
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;QML_DISABLE_DISK_CACHE=1")
endforeach()

# Compile and exercise the Windows demo network boundary on every test host.
add_executable(pmg_windowsdemo_test
    ${PMG_SOURCE_ROOT}/test/platform/network/windowsdemotest.cpp
    ${PMG_SOURCE_ROOT}/platform/network/common/qmlnetworkoperation.h
    ${PMG_SOURCE_ROOT}/platform/network/windows/windowsnetworkoperation.cpp
    ${PMG_SOURCE_ROOT}/platform/network/windows/windowsnetworkinterfacequery.cpp
    ${PMG_SOURCE_ROOT}/platform/filetransfer/sftptransfer.cpp
    ${PMG_SOURCE_ROOT}/platform/filetransfer/sftptransfer.h)
target_compile_definitions(pmg_windowsdemo_test PRIVATE PMG_WINDOWS_DEMO=1)
target_include_directories(pmg_windowsdemo_test PRIVATE ${PMG_SOURCE_ROOT})
target_link_libraries(pmg_windowsdemo_test PRIVATE Qt6::Core Qt6::Network Qt6::Concurrent Qt6::Test)
if(MSVC)
    target_compile_options(pmg_windowsdemo_test PRIVATE /utf-8)
endif()
set_target_properties(pmg_windowsdemo_test PROPERTIES AUTOMOC ON)
add_test(NAME windowsdemo COMMAND pmg_windowsdemo_test)
set_tests_properties(windowsdemo PROPERTIES TIMEOUT 30 LABELS "platform;network;qt6")
