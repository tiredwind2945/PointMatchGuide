# tools 模块测试目标。由 test/tests.cmake 统一引入。

add_executable(pmg_104_smoke
    test/tools/iec104smoketest.cpp
    pointmatch/common/core/ptmverifier.cpp
)
target_include_directories(pmg_104_smoke PRIVATE
    ${PROJECT_SOURCE_DIR}

    ${PROJECT_SOURCE_DIR}/logging
)
target_link_libraries(pmg_104_smoke PRIVATE Qt5::Core Qt5::Network PowerComm::IEC104)
if(WIN32)
    target_link_libraries(pmg_104_smoke PRIVATE ws2_32)
endif()

add_executable(pmg_104_gi_test
    test/tools/iec104gitest.cpp
)
target_include_directories(pmg_104_gi_test PRIVATE
    ${PROJECT_SOURCE_DIR}
)
target_link_libraries(pmg_104_gi_test PRIVATE Qt5::Core Qt5::Network PowerComm::IEC104)
if(WIN32)
    target_link_libraries(pmg_104_gi_test PRIVATE ws2_32)
endif()


add_executable(pmg_iec61850uiburst_test
    test/tools/iec61850uibursttest.cpp
    ui/widgets/framepreviewbuffer.cpp
    ui/widgets/framepreviewbuffer.h
    ui/widgets/communicationeventwidget.cpp
    ui/widgets/communicationeventwidget.h
    ui/widgets/framepreviewwidget.cpp
    ui/widgets/framepreviewwidget.h
    simulation/core/iec61850gisummary.cpp
    simulation/core/iec61850gisummary.h
    simulation/core/simu61850pointbuilder.cpp
    simulation/models/simu61850model.cpp
    simulation/models/simu61850model.h
    ui/models/columnfilterproxymodel.cpp
    ui/models/columnfilterproxymodel.h
    simulation/models/simu61850filterproxy.cpp
    simulation/models/simu61850filterproxy.h)
target_include_directories(pmg_iec61850uiburst_test PRIVATE
    ${PROJECT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/ui/models)
target_link_libraries(pmg_iec61850uiburst_test PRIVATE Qt5::Widgets Qt5::Test PowerComm::Data)
set_target_properties(pmg_iec61850uiburst_test PROPERTIES AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME iec61850uiburst COMMAND pmg_iec61850uiburst_test -o -,txt)
set_tests_properties(iec61850uiburst PROPERTIES TIMEOUT 30 LABELS "ui;integration;smoke")
if(WIN32)
    set_tests_properties(iec61850uiburst PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows")
else()
    set_tests_properties(iec61850uiburst PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

add_executable(pmg_iec61850trafficbuffer_test
    test/tools/iec61850trafficbuffertest.cpp
    ${POWERCOMMCORE_SOURCE_DIR}/src/iec61850/servertrafficbuffer.cpp)
target_include_directories(pmg_iec61850trafficbuffer_test PRIVATE
    ${POWERCOMMCORE_SOURCE_DIR}/include
    ${POWERCOMMCORE_SOURCE_DIR}/src/iec61850)
target_link_libraries(pmg_iec61850trafficbuffer_test PRIVATE Qt5::Core Qt5::Test)
set_target_properties(pmg_iec61850trafficbuffer_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME iec61850trafficbuffer
    COMMAND pmg_iec61850trafficbuffer_test -o -,txt)
set_tests_properties(iec61850trafficbuffer PROPERTIES
    TIMEOUT 10 LABELS "iec61850;performance;regression")

add_executable(pmg_iec61850dataupdaterequest_test
    ${POWERCOMMCORE_SOURCE_DIR}/tests/testiec61850dataupdaterequest.cpp
    ${POWERCOMMCORE_SOURCE_DIR}/src/iec61850/dataupdaterequest.cpp)
target_include_directories(pmg_iec61850dataupdaterequest_test PRIVATE
    ${POWERCOMMCORE_SOURCE_DIR}/src/iec61850)
target_link_libraries(pmg_iec61850dataupdaterequest_test PRIVATE Qt5::Core)
set_target_properties(pmg_iec61850dataupdaterequest_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME iec61850dataupdaterequest COMMAND pmg_iec61850dataupdaterequest_test)
set_tests_properties(iec61850dataupdaterequest PROPERTIES TIMEOUT 30 LABELS "unit;protocol")

add_executable(pmg_iec104initializationmarker_test
    test/tools/iec104initializationmarkertest.cpp
)
target_include_directories(pmg_iec104initializationmarker_test PRIVATE
    ${PROJECT_SOURCE_DIR}
)
target_link_libraries(pmg_iec104initializationmarker_test PRIVATE
    Qt5::Core Qt5::Network PowerComm::IEC104)
if(WIN32)
    target_link_libraries(pmg_iec104initializationmarker_test PRIVATE ws2_32)
endif()
set_target_properties(pmg_iec104initializationmarker_test PROPERTIES AUTOUIC OFF AUTORCC OFF)
add_test(NAME iec104initializationmarker COMMAND pmg_iec104initializationmarker_test)

add_executable(pmg_iec61850clientdialog_test
    test/tools/iec61850clientdialogtest.cpp
    tools/iec61850client/iec61850clientdialog.cpp
    tools/iec61850client/iec61850clientdialog.ui
    ui/theme/themestyle.cpp
    ui/theme/themestyle.h
    ui/theme/apptheme.cpp
    ui/theme/apptheme.h
    pointmatchguide.qrc
    ui/widgets/framepreviewbuffer.cpp
    ui/widgets/framepreviewbuffer.h
    ui/widgets/communicationeventwidget.cpp
    ui/widgets/communicationeventwidget.h
    ui/widgets/framepreviewwidget.cpp
    ui/widgets/framepreviewwidget.h
)
target_include_directories(pmg_iec61850clientdialog_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/ui
    ${PROJECT_SOURCE_DIR}/ui/dialogs
    ${PROJECT_SOURCE_DIR}/ui/models
)
target_link_libraries(pmg_iec61850clientdialog_test PRIVATE
    Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Network Qt5::Xml Qt5::Test
    PowerComm::IEC61850Client PowerComm::Data)
add_test(NAME iec61850clientdialog COMMAND pmg_iec61850clientdialog_test)

add_executable(pmg_iec61850reportdecoder_test
    test/tools/iec61850reportdecodertest.cpp
)
target_include_directories(pmg_iec61850reportdecoder_test PRIVATE
    ${PROJECT_SOURCE_DIR}
)
target_link_libraries(pmg_iec61850reportdecoder_test PRIVATE
    Qt5::Core Qt5::Network Qt5::Test PowerComm::IEC61850Client)
add_test(NAME iec61850reportdecoder COMMAND pmg_iec61850reportdecoder_test)

add_executable(pmg_iec61850traffic_test
    test/tools/iec61850traffictest.cpp)
target_include_directories(pmg_iec61850traffic_test PRIVATE
    ${POWERCOMMCORE_SOURCE_DIR}/include ${POWERCOMMCORE_SOURCE_DIR}/src/iec61850
    ${POWERCOMMCORE_SOURCE_DIR}/3rdparty/61850/mmssrc
    ${POWERCOMMCORE_SOURCE_DIR}/3rdparty/61850/mmssrv
    ${POWERCOMMCORE_SOURCE_DIR}/3rdparty/61850/p61850srv
    ${POWERCOMMCORE_SOURCE_DIR}/3rdparty/61850/tool
    ${POWERCOMMCORE_SOURCE_DIR}/3rdparty/61850/inc
    ${POWERCOMMCORE_SOURCE_DIR}/3rdparty/61850/mmslite/inc)
target_compile_definitions(pmg_iec61850traffic_test PRIVATE MMS_LITE DEBUG_SISCO P61850SRV_STATIC MMSSRV_STATIC)
target_link_libraries(pmg_iec61850traffic_test PRIVATE
    Qt5::Core Qt5::Test PowerComm::IEC61850Server Threads::Threads)
set_target_properties(pmg_iec61850traffic_test PROPERTIES AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME iec61850traffic COMMAND pmg_iec61850traffic_test)
set_tests_properties(iec61850traffic PROPERTIES TIMEOUT 30 LABELS "protocol;integration;stress")

add_executable(pmg_iec61850serverfacade_test
    test/tools/iec61850serverfacadetest.cpp
)
target_include_directories(pmg_iec61850serverfacade_test PRIVATE
    ${PROJECT_SOURCE_DIR}
)
target_link_libraries(pmg_iec61850serverfacade_test PRIVATE
    Qt5::Core Qt5::Network Qt5::Xml Qt5::Test PowerComm::IEC61850Server
)
add_test(NAME iec61850serverfacade COMMAND pmg_iec61850serverfacade_test)

add_executable(pmg_filetransfercore_test
    test/tools/filetransfercoretest.cpp
    tools/filetransfer/core/remotefileinfo.cpp
    tools/filetransfer/core/fileformatutil.cpp
    tools/filetransfer/core/filetransferstatemachine.cpp
)
target_include_directories(pmg_filetransfercore_test PRIVATE
    ${PROJECT_SOURCE_DIR}

)
target_link_libraries(pmg_filetransfercore_test PRIVATE Qt5::Core)
set_target_properties(pmg_filetransfercore_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME filetransfercore COMMAND pmg_filetransfercore_test)

add_executable(pmg_filetransferlifecycle_test
    test/tools/filetransferlifecycletest.cpp
    tools/filetransfer/core/remotefileinfo.cpp
    tools/filetransfer/core/filetransferstatemachine.cpp
    tools/filetransfer/protocol/ifiletransferclient.cpp
    tools/filetransfer/protocol/filetransferfactory.cpp
    tools/filetransfer/protocol/iec104filetransferclient.cpp
    tools/filetransfer/protocol/iec61850filetransferclient.cpp
    tools/filetransfer/ui/filetransfercontroller.cpp
)
target_include_directories(pmg_filetransferlifecycle_test PRIVATE
    ${PROJECT_SOURCE_DIR}

    ${PROJECT_SOURCE_DIR}/tools/filetransfer/protocol
    ${PROJECT_SOURCE_DIR}/tools/filetransfer/ui
)
target_link_libraries(pmg_filetransferlifecycle_test PRIVATE Qt5::Core Qt5::Network)
set_target_properties(pmg_filetransferlifecycle_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME filetransferlifecycle COMMAND pmg_filetransferlifecycle_test)

add_executable(pmg_networktoolvalidation_test
    test/tools/networktoolvalidationtest.cpp
    tools/networktool/core/networktoolservices.cpp
    tools/networktool/core/networktoolvalidation.cpp
)
target_include_directories(pmg_networktoolvalidation_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_networktoolvalidation_test PRIVATE Qt5::Core Qt5::Network Qt5::Test)
if(WIN32)
    target_link_libraries(pmg_networktoolvalidation_test PRIVATE ws2_32 iphlpapi)
endif()
set_target_properties(pmg_networktoolvalidation_test PROPERTIES AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME networktoolvalidation COMMAND pmg_networktoolvalidation_test)

add_executable(pmg_networktoolcontroller_test
    test/tools/networktoolcontrollertest.cpp
    tools/networktool/core/networktoolservices.cpp
    tools/networktool/core/networktoolvalidation.cpp
    tools/networktool/ui/networktoolcontroller.cpp
    tools/networktool/ui/networktoolcontroller.h
)
target_include_directories(pmg_networktoolcontroller_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_networktoolcontroller_test PRIVATE
    Qt5::Core Qt5::Network Qt5::Concurrent Qt5::Test)
if(WIN32)
    target_link_libraries(pmg_networktoolcontroller_test PRIVATE ws2_32 iphlpapi)
endif()
set_target_properties(pmg_networktoolcontroller_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME networktoolcontroller COMMAND pmg_networktoolcontroller_test)

add_executable(pmg_iec61850networkconfigdialog_test
    test/tools/iec61850networkconfigdialogtest.cpp
    tools/iec61850server/iec61850networkconfigdialog.cpp
    tools/iec61850server/iec61850networkconfigdialog.ui
    ui/components/network/iec61850networkconfigwidget.cpp
    ui/components/network/iec61850networkconfigwidget.ui
    platform/network/common/iec61850networkvalidation.cpp
    platform/network/common/networkinterfacequery.cpp
    pointmatchguide.qrc
)
if(WIN32)
    target_sources(pmg_iec61850networkconfigdialog_test PRIVATE
        platform/network/windows/windowsnetworkinterfacequery.cpp)
else()
    target_sources(pmg_iec61850networkconfigdialog_test PRIVATE
        platform/network/linux/linuxnetworkinterfacequery.cpp)
endif()
target_include_directories(pmg_iec61850networkconfigdialog_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_iec61850networkconfigdialog_test PRIVATE
    Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Svg Qt5::Network Qt5::Test)
if(WIN32)
    target_link_libraries(pmg_iec61850networkconfigdialog_test PRIVATE ws2_32 iphlpapi)
endif()
set_target_properties(pmg_iec61850networkconfigdialog_test PROPERTIES
    AUTOMOC ON AUTOUIC ON AUTORCC ON)
add_test(NAME iec61850networkconfigdialog COMMAND pmg_iec61850networkconfigdialog_test)

add_library(pmg_networktool_compile_test OBJECT
    tools/networktool/core/networktoolservices.h
    tools/networktool/core/networktoolservices.cpp
    tools/networktool/core/networktoolvalidation.cpp
    tools/networktool/ui/networktoolcontroller.cpp
    tools/networktool/ui/networktoolcontroller.h
    tools/networktool/ui/networktooldialog.cpp
    tools/networktool/ui/networktooldialog.h
    tools/networktool/ui/networktooldialog.ui
    tools/networktool/ui/networktoolsettingsdialog.cpp
    tools/networktool/ui/networktoolsettingsdialog.h
    tools/networktool/ui/networktoolsettingsdialog.ui
)
target_include_directories(pmg_networktool_compile_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/ui/controllers
    ${PROJECT_SOURCE_DIR}/ui/dialogs
)
target_link_libraries(pmg_networktool_compile_test PRIVATE
    Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Network Qt5::Concurrent)
if(WIN32)
    target_link_libraries(pmg_networktool_compile_test PRIVATE ws2_32 iphlpapi)
endif()
set_target_properties(pmg_networktool_compile_test PROPERTIES AUTOMOC ON AUTOUIC ON AUTORCC OFF)
