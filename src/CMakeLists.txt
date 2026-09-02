# 与直接依赖 PowerCommCore 的最低版本保持一致，避免配置到子工程时才失败。
cmake_minimum_required(VERSION 3.22)
project(PointMatchGuide
    VERSION 0.1
    LANGUAGES CXX
)

# 日常只构建主程序及其依赖；测试、诊断程序和编译回归需显式开启。
option(BUILD_TESTING "构建 PointMatchGuide 测试和诊断程序" OFF)
if(BUILD_TESTING)
    enable_testing()
endif()

# 构建布局：
#   .build  —— 编译中间文件（CMakeFiles/obj/build.ninja 等，见 CMakePresets.json binaryDir）
#   install —— 产物输出：exe/dll → install/bin，静态库 → install/lib/<config>
# 可用 -DDEP_ROOT=... 覆盖 install 位置。
set(DEP_ROOT "${PROJECT_SOURCE_DIR}/../install" CACHE PATH "依赖与产物输出根目录")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${DEP_ROOT}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${DEP_ROOT}/bin)
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${DEP_ROOT}/lib/debug)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${DEP_ROOT}/bin/debug)
    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${DEP_ROOT}/bin/debug)
else()
    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${DEP_ROOT}/lib/release)
endif()
# 设置C++标准
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# 移植层(SISCO 协议栈)大量使用 #if defined(linux) 判断平台；
# 开启 C++ 扩展(gnu++17)会连带引入该宏，此处手动补充以兼容严格标准编译
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_compile_definitions(linux)
endif()
# MSVC 下将源文件编码统一为 UTF-8（解决中文注释/字符串乱码）
if(MSVC)
    add_compile_options("/utf-8")
endif()
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)	# # 导出编译数据库，供 clangd、AI、静态分析工具使用
set(CMAKE_INCLUDE_CURRENT_DIR ON)   	# 让 moc/uic 能找到当前目录头文件
# 设置Qt的moc/uic/rcc文件自动输出
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
# 重构后 .ui 按 app、dialogs 和 pages 分层，ui/controllers 下的控制器仍会
# include "ui_mainwindow.h"，
# 需让 AutoUic 在 .ui 所在目录查找，否则报 "user interface file ... could not be found"。
set(CMAKE_AUTOUIC_SEARCH_PATHS
    ${CMAKE_CURRENT_SOURCE_DIR}/ui
    ${CMAKE_CURRENT_SOURCE_DIR}/app
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/dialogs
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/pages/import
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/pages/network
    ${CMAKE_CURRENT_SOURCE_DIR}/custom_widgets
    ${CMAKE_CURRENT_SOURCE_DIR}/pointmatch/common/ui
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/launcher
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/filediff
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/filetransfer/ui
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/networktool/ui
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/iec104client
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/iec104server
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/iec61850client
    ${CMAKE_CURRENT_SOURCE_DIR}/tools/iec61850server
)

# 查找 Qt5 模块：不再硬编码路径。
# 优先级：-DQt5_DIR / -DCMAKE_PREFIX_PATH > 平台已知安装位置回退
if(NOT Qt5_DIR AND NOT CMAKE_PREFIX_PATH)
    if(WIN32)
        foreach(_qt_hint
                "C:/Qt/5.15.2/msvc2019_64/lib/cmake/Qt5"
                "C:/Qt/5.15.2/mingw81_64/lib/cmake/Qt5")
            if(EXISTS "${_qt_hint}")
                set(Qt5_DIR "${_qt_hint}")
                break()
            endif()
        endforeach()
    else()
        # 麒麟/Ubuntu 部署机 Qt 安装位置
        if(EXISTS "/usr/wiscom/tools/Qt5.15.2/5.15.2/gcc_64/lib/cmake/Qt5")
            set(Qt5_DIR "/usr/wiscom/tools/Qt5.15.2/5.15.2/gcc_64/lib/cmake/Qt5")
        endif()
    endif()
endif()
find_package(Qt5 REQUIRED COMPONENTS
    Widgets
    Xml
    Network
    WebSockets
    Concurrent
    Sql
    Svg
    # SerialPort    # IEC103 串口模块暂未启用，待需要时取消注释
)
# 主程序不依赖 Qt Test，只有启用测试时才要求安装该模块。
if(BUILD_TESTING)
    find_package(Qt5 REQUIRED COMPONENTS Test)
endif()

# std::thread 的系统依赖必须显式声明，不能依赖 Qt 或协议库间接带入 pthread。
set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)

# 公共通信核心只维护于 PowerCommCore。默认使用同级源码，也可由调用方覆盖路径。
set(POWERCOMMCORE_SOURCE_DIR "${PROJECT_SOURCE_DIR}/../../powercommcore" CACHE PATH
    "PowerCommCore 源码根目录")
if(NOT EXISTS "${POWERCOMMCORE_SOURCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "未找到 PowerCommCore：${POWERCOMMCORE_SOURCE_DIR}")
endif()
set(POWERCOMM_BUILD_IEC103 OFF CACHE BOOL "pointmatchguide 暂不启用 IEC103" FORCE)
set(POWERCOMM_BUILD_DATA ON CACHE BOOL "pointmatchguide 使用 PowerCommCore 工程数据模块" FORCE)
set(POWERCOMM_BUILD_TIMESYNC ON CACHE BOOL "pointmatchguide 使用 PowerCommCore SNTP 对时模块" FORCE)
set(POWERCOMM_QXLSX_SOURCE_DIR "${PROJECT_SOURCE_DIR}/../3rdparty/QXlsx" CACHE PATH
    "PowerCommCore 主站点表解析使用的 QXlsx 源码" FORCE)
set(POWERCOMM_BUILD_XLSX ON CACHE BOOL "pointmatchguide 使用 PowerCommCore 主站点表解析" FORCE)
set(POWERCOMM_BUILD_TESTS OFF CACHE BOOL "由上层项目管理测试" FORCE)
add_subdirectory("${POWERCOMMCORE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/powercommcore")

# PowerCommCore 的 lib60870 同时创建静态库 lib60870 和共享库 lib60870-shared。
# MSVC 共享库的导入库默认也叫 lib60870.lib，会与静态库在 install/lib/release 冲突。
# 当前产品只链接静态库，因此将共享库导入库单独放到 install/lib/import；DLL 仍输出到 install/bin。
if(TARGET lib60870-shared)
    set_target_properties(lib60870-shared PROPERTIES
        ARCHIVE_OUTPUT_DIRECTORY "${DEP_ROOT}/lib/import"
        ARCHIVE_OUTPUT_DIRECTORY_RELEASE "${DEP_ROOT}/lib/import"
    )
endif()

# 源代码文件。四种对点模式集中于 pointmatch，每种模式内部保留 core/store/ui 边界。
set(SRC_FILES
    ui/theme/thememanager.cpp
    ui/theme/themestyle.cpp
    ui/context/projectuicontext.h
    app/main.cpp
    platform/timesync/iec61850timesyncservice.cpp
    platform/timesync/iec61850timesyncservice.h
    platform/timesync/continuoussntprunner.cpp
    platform/timesync/continuoussntprunner.h
    platform/network/linuxdirectlinkrouteexecutor.cpp
    platform/network/linuxdirectlinkrouteexecutor.h
    platform/network/networkhelper.h
    ui/helpers/simuuihelper.h
    core/simulation/iec61850simulationpolicy.h
    app/mainwindow.cpp
    platform/privilege/privilegedsockettransfer.cpp
    platform/privilege/privilegedsockettransfer.h
    ui/dialogs/importscddialog.cpp
    ui/controllers/importcontroller.cpp
    ui/controllers/validationcontroller.cpp
    ui/controllers/networkconfigcontroller.cpp
    ui/controllers/linuxdirectlinkroutecontroller.cpp
    ui/controllers/channelconfigcontroller.cpp
    ui/controllers/simu104controller.cpp
    ui/controllers/simu61850controller.cpp
    ui/controllers/simu61850controllerupdates.cpp
    ui/controllers/simu61850controllersessions.cpp
    pointmatch/common/ui/pointmatchtransportadapter.cpp
    pointmatch/common/ui/pointmatchtransportadapter.h
    pointmatch/stationremotecheck/ui/stationremotecheckcontroller.cpp
    pointmatch/stationremotecheck/ui/stationremotecheckcontroller.h
    pointmatch/stationremotecheck/ui/backendverifycontroller.cpp
    pointmatch/stationremotecheck/ui/backendverifycontroller.h
    pointmatch/masterstationsimulation/ui/masterstationsimulationcontroller.cpp
    pointmatch/masterstationsimulation/ui/masterstationsimulationcontroller.h
    pointmatch/masterstationpointmatch/ui/masterstationpointmatchcontroller.cpp
    pointmatch/masterstationpointmatch/ui/masterstationpointmatchcontroller.h
    pointmatch/sequenceforwarding/ui/sequenceforwardingcontroller.cpp
    pointmatch/sequenceforwarding/ui/sequenceforwardingcontroller.h
    pointmatch/sequenceforwarding/ui/sequenceforwardingtable.cpp
    pointmatch/sequenceforwarding/ui/sequenceforwardingtable.h
    ui/controllers/reportpagecontroller.cpp
    core/projectmanager.cpp
    models/importfilestatus.cpp
    ui/controllers/importfilecards.cpp
    ui/pages/import/importpagewidget.cpp
    ui/pages/import/importfilerow.cpp
    pointmatch/common/core/projectmode.cpp
    pointmatch/common/core/projectmode.h
    core/iec61850dualnetworkpolicy.cpp
    core/iec61850networkhealth.cpp
    core/iec61850networkhealth.h
    core/iec61850gisummary.cpp
    core/iec61850gisummary.h
    core/iec61850timesyncconfig.cpp
    core/iec61850timesyncconfig.h
    core/iec61850clientreadinesspolicy.cpp
    core/iec61850receiverconfig.cpp
    ui/pages/network/iec61850receiverconfigwidget.cpp
    ui/pages/network/iec61850receiverconfigwidget.h
    ui/pages/network/iec61850receiverconfigwidget.ui
    core/linuxdirectlinkroutepolicy.cpp
    core/linuxdirectlinkroutetransaction.cpp
    core/iec61850networkvalidation.cpp
    core/iec61850networkrequestbuilder.cpp
    pointmatch/common/core/ptmverifier.cpp
    pointmatch/common/core/ptmverifier.h
    pointmatch/common/core/ptmtypes.h
    pointmatch/common/core/pointmatchselection.h
    pointmatch/common/core/pointmatchtransport.h
    pointmatch/stationremotecheck/core/stationremotecheckengine.cpp
    pointmatch/stationremotecheck/core/stationremotecheckengine.h
    pointmatch/stationremotecheck/core/stationremotecheckpolicy.h
    pointmatch/sequenceforwarding/core/sequenceforwardingengine.cpp
    pointmatch/sequenceforwarding/core/sequenceforwardingengine.h
    pointmatch/sequenceforwarding/core/sequenceforwarding.cpp
    pointmatch/sequenceforwarding/core/sequenceforwarding.h
    core/gatewaynetworkpolicy.cpp
    core/gatewaynetworkpolicy.h
    pointmatch/masterstationpointmatch/core/masterstationpointmatchengine.cpp
    pointmatch/masterstationpointmatch/core/masterstationpointmatchengine.h
    pointmatch/masterstationpointmatch/core/masterstationmappingpolicy.h
    pointmatch/masterstationpointmatch/core/masterstationrowfilter.h
    pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.cpp
    pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.h
    pointmatch/stationremotecheck/store/backendverificationstore.cpp
    pointmatch/stationremotecheck/store/backendverificationstore.h
    pointmatch/sequenceforwarding/store/sequenceforwardingstore.cpp
    pointmatch/sequenceforwarding/store/sequenceforwardingstore.h
    pointmatch/stationremotecheck/core/backendverifier.cpp
    pointmatch/stationremotecheck/core/backendverifier.h
    core/reportbuilder.cpp
    pointmatch/masterstationpointmatch/core/masterstationreportbuilder.cpp
    core/reportpdfwriter.cpp
    ui/dialogs/logindialog.cpp
    ui/dialogs/usermanagerdialog.cpp
    ui/dialogs/projectmanagerdialog.cpp
    ui/dialogs/projecteditdialog.cpp
    pointmatch/common/ui/projectmodedialog.cpp
    pointmatch/common/ui/projectmodedialog.h
    ui/dialogs/mappingmanagerdialog.cpp
    ui/dialogs/protocol61850dialog.cpp
    ui/dialogs/pointmatchconfigdialog.cpp
    ui/dialogs/filecontentdialog.cpp
    ui/dialogs/filecontentviewstate.cpp
    ui/dialogs/masteroffsetdialog.cpp
    tools/filediff/filediffdialog.cpp
    tools/launcher/applauncherdialog.cpp
    tools/iec104server/iec104serverdialog.cpp
    tools/iec104client/iec104clientdialog.cpp
    tools/iec61850server/iec61850serverdialog.cpp
    tools/iec61850server/iec61850networkconfigdialog.cpp
    tools/iec61850client/iec61850clientdialog.cpp
    logging/logcategories.cpp
    logging/logmanager.cpp
    logging/asynclogwriter.cpp
    ui/dialogs/logwindow.cpp
    tools/filetransfer/ui/filetransferdialog.cpp
    tools/filetransfer/ui/filetransfercontroller.cpp
    tools/networktool/ui/networktooldialog.cpp
    tools/networktool/ui/networktoolsettingsdialog.cpp
    tools/networktool/ui/networktoolcontroller.cpp
    tools/networktool/core/networktooltypes.h
    tools/networktool/core/networktoolservices.h
    tools/networktool/core/networktoolvalidation.cpp
    tools/filetransfer/core/remotefileinfo.cpp
    tools/filetransfer/core/fileformatutil.cpp
    tools/filetransfer/core/filetransferstatemachine.cpp
    tools/filetransfer/protocol/ifiletransferclient.cpp
    tools/filetransfer/protocol/filetransferfactory.cpp
    tools/filetransfer/protocol/iec104filetransferclient.cpp
    tools/filetransfer/protocol/iec61850filetransferclient.cpp
)
set(PROJECT_DATA_FILES
    projectdata/import/scdworker.h
    projectdata/import/excelimportworker.h
    projectdata/import/excelimportworker.cpp
    projectdata/import/pendingfileimport.h
    projectdata/import/pendingfileimport.cpp
    ui/helpers/asyncutil.h
    projectdata/import/rcdimportworker.h
    projectdata/import/rcdimportworker.cpp
    projectdata/import/scdwriteworker.h
    projectdata/import/scdwriteworker.cpp
    projectdata/validate/filevalidationworker.h
    projectdata/validate/filevalidationworker.cpp
    projectdata/validate/coherencecheckworker.h
    projectdata/validate/coherencecheckworker.cpp
    projectdata/validate/validationoverview.h
    projectdata/validate/validationstate.h
    projectdata/validate/validationstate.cpp
    projectdata/validate/scdvalidator.cpp
    projectdata/validate/rcdvalidator.cpp
    projectdata/validate/mappingvalidator.cpp
    projectdata/validate/signalreferencecheck.h
    projectdata/validate/signalreferencecheck.cpp
    projectdata/validate/pointtablevalidator.cpp
    projectdata/validate/cimevalidator.cpp
    projectdata/validate/validatormanager.cpp
    projectdata/matching/refmatcher.h
    projectdata/matching/refmatcher.cpp
    projectdata/matching/powerdictmanager.h
    projectdata/matching/powerdictmanager.cpp
    projectdata/matching/powerpointenginepro.h
    projectdata/matching/powerpointenginepro.cpp
    projectdata/mapping/mappingrebuild.h
    projectdata/mapping/mappingrebuild.cpp
)
set(STORE_FILES
    store/facade/dbmanager.cpp
    store/facade/dbmanager.h
    store/metadata/configstore.cpp
    store/metadata/configstore.h
    store/metadata/projectstore.cpp
    store/metadata/projectstore.h
    store/configuration/channelconfigstore.cpp
    store/configuration/channelconfigstore.h
    store/configuration/pointmatchconfigstore.cpp
    store/configuration/pointmatchconfigstore.h
    store/configuration/pointtableimportconfigstore.cpp
    store/configuration/pointtableimportconfigstore.h
    store/pointdata/iedstore.cpp
    store/pointdata/iedstore.h
    store/pointdata/mappingstore.cpp
    store/pointdata/mappingstore.h
    store/pointdata/pointtablestore.cpp
    store/pointdata/pointtablestore.h
)
set(CUSTOM_WIDGET_FILES
    custom_widgets/apptheme.cpp
    custom_widgets/communicationeventwidget.cpp
    custom_widgets/communicationeventwidget.h
    custom_widgets/framepreviewwidget.cpp
    custom_widgets/framepreviewwidget.h
    custom_widgets/framepreviewbuffer.cpp
    custom_widgets/framepreviewbuffer.h
    custom_widgets/themepreviewbutton.cpp
    custom_widgets/stepbar.cpp
    custom_widgets/wrappinglabel.cpp
    custom_widgets/wrappinglabel.h
    custom_widgets/iec61850networkconfigwidget.cpp
    custom_widgets/dropfilelineedit.cpp
    custom_widgets/filterheaderview.cpp
    custom_widgets/modeslideshow/modecard.cpp
    custom_widgets/modeslideshow/modeslideshow.cpp
)
set(MODEL_FILES
    models/columnfilterproxymodel.cpp
    models/simu104model.cpp
    models/simu104filterproxy.cpp
    models/simu61850model.cpp
    models/simu61850modelload.cpp
    models/simu61850pointloader.h
    models/simu61850filterproxy.cpp
    models/mappingmodel.cpp
    models/mappingfilterproxy.cpp
)
set(SIMU104_FILES
    ui/dialogs/simu104senddialog.cpp
)
set(UI_FILES
    app/mainwindow.ui
    ui/dialogs/projectmanagerdialog.ui
    tools/filediff/filediffdialog.ui
    tools/launcher/applauncherdialog.ui
    tools/iec104server/iec104serverdialog.ui
    tools/iec104client/iec104clientdialog.ui
    tools/iec61850server/iec61850serverdialog.ui
    tools/iec61850server/iec61850networkconfigdialog.ui
    tools/iec61850client/iec61850clientdialog.ui
    ui/dialogs/filecontentdialog.ui
    ui/dialogs/masteroffsetdialog.ui
    ui/dialogs/logwindow.ui
    ui/dialogs/usermanagerdialog.ui
    ui/dialogs/projecteditdialog.ui
    pointmatch/common/ui/projectmodedialog.ui
    ui/dialogs/mappingmanagerdialog.ui
    ui/dialogs/importscddialog.ui
    ui/dialogs/logindialog.ui
    tools/filetransfer/ui/filetransferdialog.ui
    tools/networktool/ui/networktooldialog.ui
    tools/networktool/ui/networktoolsettingsdialog.ui
)
set(RESOURCE_FILES
    pointmatchguide.qrc
)

add_executable(pointmatchguide
    WIN32
    ${SRC_FILES}
    ${UI_FILES}
    ${PROJECT_DATA_FILES}
    ${STORE_FILES}
    report/excelreportwriter.cpp
    ${CUSTOM_WIDGET_FILES}
    ${MODEL_FILES}
    ${SIMU104_FILES}
    ${RESOURCE_FILES}
)

# 接收方接线方案、受控网络事务及主/独立 61850 工具的统一网络编排。
set(RECEIVER_NETWORK_SOURCES
    core/windowsnetworkresourcepolicy.cpp
    platform/network/windowsnetworkbroker.cpp
    platform/network/windowsnetworkbroker.h
    platform/network/windowsnetworkstate.cpp
    platform/network/windowsnetworkstate.h
    platform/network/windowsnetworkrows.cpp
    platform/network/windowsnetworkrows.h
    platform/network/windowsreceivernetworkexecutor.cpp
    platform/network/windowsreceivernetworkexecutor.h
    core/linuxnetworkresourcecodec.cpp
    core/receivernetworkplan.cpp
    core/managednetworktransaction.cpp
    platform/network/linuxreceivernetworkexecutor.cpp
    platform/network/linuxreceivernetworkexecutor.h
    app/mainwindownetwork.cpp
    ui/controllers/channelconfigreceivernetwork.cpp
    ui/controllers/networkreceiverapply.cpp
    ui/controllers/receivernetworkapplycontroller.cpp
    ui/controllers/receivernetworkapplycontroller.h
    ui/controllers/simu61850networkstart.cpp
)
target_sources(pointmatchguide PRIVATE ${RECEIVER_NETWORK_SOURCES})
# 第三方头文件
target_include_directories(pointmatchguide
    PRIVATE
        ${PROJECT_SOURCE_DIR}
        ${PROJECT_SOURCE_DIR}/include
        ${PROJECT_SOURCE_DIR}/app
        ${PROJECT_SOURCE_DIR}/core
        ${PROJECT_SOURCE_DIR}/ui/controllers
        ${PROJECT_SOURCE_DIR}/ui/dialogs
        ${PROJECT_SOURCE_DIR}/store
        ${PROJECT_SOURCE_DIR}/custom_widgets
        ${PROJECT_SOURCE_DIR}/custom_widgets/modeslideshow
        ${PROJECT_SOURCE_DIR}/models
        ${PROJECT_SOURCE_DIR}/tools/filetransfer/core
        ${PROJECT_SOURCE_DIR}/tools/filetransfer/protocol
        ${PROJECT_SOURCE_DIR}/tools/filetransfer/ui
        ${PROJECT_SOURCE_DIR}/tools/networktool/core
        ${PROJECT_SOURCE_DIR}/tools/networktool/ui
        ${PROJECT_SOURCE_DIR}/platform/network
        ${PROJECT_SOURCE_DIR}/platform/timesync
        ${PROJECT_SOURCE_DIR}/ui/helpers
        ${PROJECT_SOURCE_DIR}/pointmatch/common/core
        ${PROJECT_SOURCE_DIR}/pointmatch/common/ui
        ${PROJECT_SOURCE_DIR}/pointmatch/stationremotecheck/core
        ${PROJECT_SOURCE_DIR}/pointmatch/stationremotecheck/store
        ${PROJECT_SOURCE_DIR}/pointmatch/stationremotecheck/ui
        ${PROJECT_SOURCE_DIR}/pointmatch/masterstationsimulation/ui
        ${PROJECT_SOURCE_DIR}/pointmatch/masterstationpointmatch/core
        ${PROJECT_SOURCE_DIR}/pointmatch/masterstationpointmatch/store
        ${PROJECT_SOURCE_DIR}/pointmatch/masterstationpointmatch/ui
        ${PROJECT_SOURCE_DIR}/pointmatch/sequenceforwarding/core
        ${PROJECT_SOURCE_DIR}/pointmatch/sequenceforwarding/store
        ${PROJECT_SOURCE_DIR}/pointmatch/sequenceforwarding/ui
)
# 外部共享头文件目录（部署环境存在时使用，可 -DEXT_INC_DIR=... 覆盖）
set(EXT_INC_DIR "${PROJECT_SOURCE_DIR}/../../../inc" CACHE PATH "外部共享头文件目录（可选）")
if(EXISTS "${EXT_INC_DIR}")
    target_include_directories(pointmatchguide PRIVATE ${EXT_INC_DIR})
endif()

# 链接库
target_link_libraries(pointmatchguide
    PRIVATE
        Qt5::Widgets
        Qt5::Xml
        Qt5::Network
        Qt5::WebSockets
        Qt5::Concurrent
        Qt5::Sql
        Qt5::Svg
        Threads::Threads
        PowerComm::IEC104
        PowerComm::IEC61850
        PowerComm::TimeSync
        PowerComm::Data
        PowerComm::PlatformHelpers
        # Qt5::SerialPort   # IEC103 串口模块暂未启用
)
if(WIN32)
    # QXlsx 由 add_subdirectory 提供；网络枚举（GetAdaptersAddresses）
    # 与 UAC 提权（ShellExecuteW）需要系统库
    target_link_libraries(pointmatchguide PRIVATE
        QXlsx::QXlsx ws2_32 iphlpapi shell32 advapi32)
else()
    # QXlsx 与 Windows 一致，由 3rdparty/QXlsx 源码 add_subdirectory 提供
    target_link_libraries(pointmatchguide PRIVATE QXlsx::QXlsx)
endif()

# 测试与诊断程序仅在显式开启时加入构建，避免日常重复编译产品源码。
if(BUILD_TESTING)
    # 独立表单/样式回归，不启动主程序或协议服务。
    add_subdirectory(test/uistyle)
    include(test/tests.cmake)
endif()
