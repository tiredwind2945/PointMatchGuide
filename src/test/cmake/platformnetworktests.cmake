# platform/network 模块测试目标。由 test/tests.cmake 统一引入。

add_executable(pmg_networkdhcpconfiguration_test
    test/platform/network/networkdhcpconfigurationtest.cpp
    platform/network/common/networkdhcpconfiguration.cpp
)
target_include_directories(pmg_networkdhcpconfiguration_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_networkdhcpconfiguration_test PRIVATE Qt5::Core Qt5::Test)
set_target_properties(pmg_networkdhcpconfiguration_test PROPERTIES AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME networkdhcpconfiguration COMMAND pmg_networkdhcpconfiguration_test)

add_executable(pmg_iec61850clientreadinesspolicy_test
    test/platform/network/iec61850clientreadinesspolicytest.cpp
    platform/network/common/iec61850clientreadinesspolicy.cpp
    platform/network/common/iec61850clientreadinesspolicy.h
)
target_include_directories(pmg_iec61850clientreadinesspolicy_test PRIVATE
    ${PROJECT_SOURCE_DIR}

)
target_link_libraries(pmg_iec61850clientreadinesspolicy_test PRIVATE Qt5::Core Qt5::Network)
set_target_properties(pmg_iec61850clientreadinesspolicy_test PROPERTIES
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME iec61850clientreadinesspolicy COMMAND pmg_iec61850clientreadinesspolicy_test)

add_executable(pmg_linuxdirectlinkroutepolicy_test
    test/platform/network/linuxdirectlinkroutepolicytest.cpp
    platform/network/common/iec61850networkvalidation.cpp
    platform/network/linux/linuxdirectlinkroutepolicy.cpp
    platform/network/linux/linuxdirectlinkroutepolicy.h
)
target_include_directories(pmg_linuxdirectlinkroutepolicy_test PRIVATE
    ${PROJECT_SOURCE_DIR}

)
target_link_libraries(pmg_linuxdirectlinkroutepolicy_test PRIVATE Qt5::Core Qt5::Network)
set_target_properties(pmg_linuxdirectlinkroutepolicy_test PROPERTIES
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME linuxdirectlinkroutepolicy COMMAND pmg_linuxdirectlinkroutepolicy_test)

add_executable(pmg_linuxdirectlinkroutetransaction_test
    test/platform/network/linuxdirectlinkroutetransactiontest.cpp
    platform/network/linux/linuxdirectlinkroutetransaction.cpp
    platform/network/linux/linuxdirectlinkroutepolicy.cpp
    platform/network/common/iec61850networkvalidation.cpp
)
target_include_directories(pmg_linuxdirectlinkroutetransaction_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_linuxdirectlinkroutetransaction_test PRIVATE Qt5::Core Qt5::Network)
set_target_properties(pmg_linuxdirectlinkroutetransaction_test PROPERTIES
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME linuxdirectlinkroutetransaction COMMAND pmg_linuxdirectlinkroutetransaction_test)

add_executable(pmg_privilegedlaunch_test
    test/platform/network/privilegedlaunchtest.cpp
    platform/privilege/privilegedprocesslauncher.cpp
)
target_include_directories(pmg_privilegedlaunch_test PRIVATE
    ${PROJECT_SOURCE_DIR}
)
target_link_libraries(pmg_privilegedlaunch_test PRIVATE Qt5::Core)
if(WIN32)
    target_link_libraries(pmg_privilegedlaunch_test PRIVATE advapi32)
endif()
set_target_properties(pmg_privilegedlaunch_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME privilegedlaunch COMMAND pmg_privilegedlaunch_test)

add_executable(pmg_networkconfigurationvalidation_test
    test/platform/network/networkconfigurationvalidationtest.cpp
    platform/network/common/networkconfigurationexecutor.cpp
)
target_include_directories(pmg_networkconfigurationvalidation_test PRIVATE
    ${PROJECT_SOURCE_DIR}
)
target_link_libraries(pmg_networkconfigurationvalidation_test PRIVATE
    Qt5::Core Qt5::Network Qt5::Test)
set_target_properties(pmg_networkconfigurationvalidation_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME networkconfigurationvalidation
    COMMAND pmg_networkconfigurationvalidation_test)

# Windows CI 也编译 Linux 适配器的 Qt Core 代码，尽早发现未被本机平台目标覆盖的语法回归。
add_library(pmg_linuxnetworkadapter_compile_test OBJECT
    platform/network/linux/linuxnetworkconfigurationexecutor.cpp
    platform/network/linux/linuxnetworkinterfacequery.cpp
)
target_include_directories(pmg_linuxnetworkadapter_compile_test PRIVATE
    ${PROJECT_SOURCE_DIR}
)
target_link_libraries(pmg_linuxnetworkadapter_compile_test PRIVATE
    Qt5::Core Qt5::Network)
set_target_properties(pmg_linuxnetworkadapter_compile_test PROPERTIES
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)

add_executable(pmg_privilegedsockettransfer_test
    test/platform/network/privilegedsockettransfertest.cpp
    platform/privilege/privilegedsockettransfer.cpp
)
target_include_directories(pmg_privilegedsockettransfer_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_privilegedsockettransfer_test PRIVATE Qt5::Core)
set_target_properties(pmg_privilegedsockettransfer_test PROPERTIES
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME privilegedsockettransfer COMMAND pmg_privilegedsockettransfer_test)

add_executable(pmg_iec61850dualnetworkpolicy_test
    test/platform/network/iec61850dualnetworkpolicytest.cpp
    platform/network/common/iec61850dualnetworkpolicy.cpp
    platform/network/common/iec61850networkvalidation.cpp
)
target_include_directories(pmg_iec61850dualnetworkpolicy_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_iec61850dualnetworkpolicy_test PRIVATE Qt5::Core Qt5::Network Qt5::Test)
set_target_properties(pmg_iec61850dualnetworkpolicy_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME iec61850dualnetworkpolicy COMMAND pmg_iec61850dualnetworkpolicy_test)

add_executable(pmg_iec61850networkhealth_test
    test/platform/network/iec61850networkhealthtest.cpp
    platform/network/common/iec61850networkhealth.cpp
)
target_include_directories(pmg_iec61850networkhealth_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_iec61850networkhealth_test PRIVATE Qt5::Core Qt5::Test)
set_target_properties(pmg_iec61850networkhealth_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME iec61850networkhealth COMMAND pmg_iec61850networkhealth_test)

add_executable(pmg_iec61850receiverconfig_test
    test/platform/network/iec61850receiverconfigtest.cpp
    platform/network/common/receivernetworkplan.cpp
    platform/network/common/iec61850receiverconfig.cpp
    platform/network/common/iec61850timesyncconfig.cpp
    platform/network/common/iec61850networkvalidation.cpp
    platform/network/common/iec61850clientreadinesspolicy.cpp
    ui/pages/network/iec61850receiverconfigwidget.cpp
    ui/pages/network/iec61850receiverconfigwidget.h
    ui/pages/network/iec61850receiverconfigwidget.ui
    ui/components/network/iec61850networkconfigwidget.cpp
    ui/components/network/iec61850networkconfigwidget.h
    ui/components/network/iec61850networkconfigwidget.ui
)
target_include_directories(pmg_iec61850receiverconfig_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_iec61850receiverconfig_test PRIVATE
    Qt5::Widgets Qt5::Network Qt5::Test)
set_target_properties(pmg_iec61850receiverconfig_test PROPERTIES
    AUTOMOC ON AUTOUIC ON AUTORCC OFF)
add_test(NAME iec61850receiverconfig COMMAND pmg_iec61850receiverconfig_test)

add_executable(pmg_receivernetworktransaction_test
    platform/network/linux/linuxnetworkresourcecodec.cpp
    test/platform/network/receivernetworktransactiontest.cpp
    platform/network/common/managednetworktransaction.cpp
    platform/network/common/receivernetworkplan.cpp
    platform/network/common/iec61850receiverconfig.cpp
    platform/network/common/iec61850networkvalidation.cpp
)
target_include_directories(pmg_receivernetworktransaction_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_receivernetworktransaction_test PRIVATE Qt5::Core Qt5::Network Qt5::Test)
set_target_properties(pmg_receivernetworktransaction_test PROPERTIES AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME receivernetworktransaction COMMAND pmg_receivernetworktransaction_test)
set_tests_properties(receivernetworktransaction PROPERTIES TIMEOUT 30 LABELS "unit;integration")

add_executable(pmg_windowsreceivernetwork_test
    test/platform/network/windowsreceivernetworktest.cpp
    platform/network/common/networkdhcpconfiguration.cpp
    platform/network/windows/windowsnetworkbroker.cpp
    platform/timesync/iec61850timesyncservice.cpp
    platform/network/windows/windowsnetworkstate.cpp
    platform/network/common/managednetworkrecovery.cpp
    platform/network/windows/windowsnetworkrows.cpp
    platform/network/windows/windowsreceivernetworkexecutor.cpp
    platform/network/windows/windowsnetworkresourcepolicy.cpp
    platform/network/common/managednetworktransaction.cpp
    platform/network/common/receivernetworkplan.cpp
    platform/network/common/iec61850receiverconfig.cpp
    platform/network/common/iec61850timesyncconfig.cpp
    platform/network/common/iec61850networkvalidation.cpp
)
target_include_directories(pmg_windowsreceivernetwork_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_windowsreceivernetwork_test PRIVATE
    PowerComm::TimeSync Qt5::Core Qt5::Network Qt5::Test)
if(WIN32)
    target_link_libraries(pmg_windowsreceivernetwork_test PRIVATE ws2_32 iphlpapi advapi32 shell32)
endif()
set_target_properties(pmg_windowsreceivernetwork_test PROPERTIES AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME windowsreceivernetwork COMMAND pmg_windowsreceivernetwork_test)
set_tests_properties(windowsreceivernetwork PROPERTIES TIMEOUT 30 LABELS "unit;integration;smoke;read-only")

add_executable(pmg_linuxreceivernetwork_smoke
    platform/network/linux/linuxnetworkresourcecodec.cpp
    test/platform/network/linuxreceivernetworksmoketest.cpp
    platform/network/linux/linuxreceivernetworkexecutor.cpp
    platform/network/common/managednetworkrecovery.cpp
    platform/network/common/managednetworktransaction.cpp
    platform/network/common/receivernetworkplan.cpp
    platform/network/common/iec61850receiverconfig.cpp
    platform/network/common/iec61850networkvalidation.cpp
)
target_include_directories(pmg_linuxreceivernetwork_smoke PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_linuxreceivernetwork_smoke PRIVATE Qt5::Core Qt5::Network)
set_target_properties(pmg_linuxreceivernetwork_smoke PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME linuxreceivernetwork_smoke COMMAND pmg_linuxreceivernetwork_smoke)
set_tests_properties(linuxreceivernetwork_smoke PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77 LABELS "smoke;linux;opt-in")

add_executable(pmg_iec61850networkvalidation_test
    test/platform/network/iec61850networkvalidationtest.cpp
    platform/network/common/iec61850networkvalidation.cpp
)
target_include_directories(pmg_iec61850networkvalidation_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_iec61850networkvalidation_test PRIVATE
    Qt5::Core Qt5::Network Qt5::Test)
set_target_properties(pmg_iec61850networkvalidation_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME iec61850networkvalidation COMMAND pmg_iec61850networkvalidation_test)

add_executable(pmg_iec61850networkrequestbuilder_test
    test/platform/network/iec61850networkrequestbuildertest.cpp
    platform/network/common/iec61850networkrequestbuilder.cpp
)
target_include_directories(pmg_iec61850networkrequestbuilder_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_iec61850networkrequestbuilder_test PRIVATE
    Qt5::Core Qt5::Test)
set_target_properties(pmg_iec61850networkrequestbuilder_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME iec61850networkrequestbuilder COMMAND pmg_iec61850networkrequestbuilder_test)
