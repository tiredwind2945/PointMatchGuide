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
# 重构后 .ui 按目录分层（app/mainwindow.ui、ui/dialogs/projectmanagerdialog.ui），
# 但 ui/controllers 下的控制器仍会 #include "ui_mainwindow.h"，
# 需让 AutoUic 在 .ui 所在目录查找，否则报 "user interface file ... could not be found"。
set(CMAKE_AUTOUIC_SEARCH_PATHS
    ${CMAKE_CURRENT_SOURCE_DIR}/ui
    ${CMAKE_CURRENT_SOURCE_DIR}/app
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/dialogs
    ${CMAKE_CURRENT_SOURCE_DIR}/custom_widgets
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

# 源代码文件（按目录分层：app=入口/主窗，core=业务服务，ui/controllers=页面控制器，ui/dialogs=对话框）
set(SRC_FILES
    ui/thememanager.cpp
    ui/themestyle.cpp
    app/main.cpp
    app/iec61850timesynchelper.cpp
    app/iec61850timesynchelper.h
    app/continuoussntphelper.cpp
    app/continuoussntphelper.h
    app/linuxdirectlinkroutehelper.cpp
    app/mainwindow.cpp
    app/privilegedsockettransfer.cpp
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
    ui/framepreviewbuffer.cpp
    ui/framepreviewbuffer.h
    ui/controllers/stationremotecheckcontroller.cpp
    ui/controllers/pointmatchtransportadapter.cpp
    ui/controllers/masterstationpointmatchcontroller.cpp
    ui/controllers/sequenceforwardingcontroller.cpp
    ui/controllers/sequenceforwardingtable.cpp
    ui/controllers/sequenceforwardingtable.h
    ui/controllers/sequenceforwardingcontroller.h
    ui/controllers/backendverifycontroller.cpp
    ui/controllers/reportpagecontroller.cpp
    core/powerdictmanager.cpp
    core/powerpointenginepro.cpp
    core/dbmanager.cpp
    core/projectmanager.cpp
    core/pendingfileimport.cpp
    models/importfilestatus.cpp
    ui/controllers/importfilecards.cpp
    ui/importpagewidget.cpp
    ui/importfilerow.cpp
    core/projectmode.cpp
core/iec61850dualnetworkpolicy.cpp
    core/iec61850networkhealth.cpp
    core/iec61850networkhealth.h
    core/iec61850gisummary.cpp
    core/iec61850gisummary.h
    core/iec61850timesyncconfig.cpp
    core/iec61850timesyncconfig.h
    core/iec61850clientreadinesspolicy.cpp
    core/iec61850receiverconfig.cpp
    ui/iec61850receiverconfigwidget.cpp
    ui/iec61850receiverconfigwidget.h
    ui/iec61850receiverconfigwidget.ui
    core/linuxdirectlinkroutepolicy.cpp
    core/linuxdirectlinkroutetransaction.cpp
    core/iec61850networkvalidation.cpp
    core/iec61850networkrequestbuilder.cpp
    core/ptmverifier.cpp
    core/pointmatchtransport.h
    core/stationremotecheckengine.cpp
    core/sequenceforwardingengine.cpp
    core/sequenceforwardingengine.h
    core/sequenceforwarding.cpp
    core/sequenceforwarding.h
    core/gatewaynetworkpolicy.cpp
    core/gatewaynetworkpolicy.h
    core/masterstationpointmatchengine.cpp
    core/masterstationpointmatchengine.h
    store/masterstationpointmatchstore.cpp
    store/masterstationpointmatchstore.h
    store/backendverificationstore.cpp
    store/backendverificationstore.h
    store/sequenceforwardingstore.cpp
    store/sequenceforwardingstore.h
    store/pointtableimportconfigstore.cpp
    store/pointtableimportconfigstore.h
    core/backendverifier.cpp
    core/reportbuilder.cpp
    core/masterstationreportbuilder.cpp
    core/reportpdfwriter.cpp
    core/refmatcher.cpp
    ui/dialogs/logindialog.cpp
    ui/dialogs/usermanagerdialog.cpp
    ui/dialogs/projectmanagerdialog.cpp
    ui/dialogs/projecteditdialog.cpp
    ui/dialogs/projectmodedialog.cpp
    ui/dialogs/mappingmanagerdialog.cpp
    ui/dialogs/protocol61850dialog.cpp
    ui/dialogs/pointmatchconfigdialog.cpp
    ui/dialogs/filecontentdialog.cpp
    ui/dialogs/filecontentviewstate.cpp
    ui/dialogs/masteroffsetdialog.cpp
    ui/dialogs/filediffdialog.cpp
    ui/dialogs/applauncherdialog.cpp
    ui/dialogs/iec104serverdialog.cpp
    ui/dialogs/iec104clientdialog.cpp
    ui/dialogs/iec61850serverdialog.cpp
    ui/dialogs/iec61850networkconfigdialog.cpp
    ui/dialogs/iec61850clientdialog.cpp
    logging/logcategories.cpp
    logging/logmanager.cpp
    logging/asynclogwriter.cpp
    ui/dialogs/logwindow.cpp
    ui/dialogs/filetransferdialog.cpp
    ui/controllers/filetransfercontroller.cpp
    ui/dialogs/networktooldialog.cpp
    ui/dialogs/networktoolsettingsdialog.cpp
    ui/controllers/networktoolcontroller.cpp
    core/networktool/networktooltypes.h
    core/networktool/networktoolservices.h
    core/networktool/networktoolvalidation.cpp
    core/filetransfer/remotefileinfo.cpp
    core/filetransfer/fileformatutil.cpp
    core/filetransfer/filetransferstatemachine.cpp
    filetransfer/ifiletransferclient.cpp
    filetransfer/filetransferfactory.cpp
    filetransfer/iec104filetransferclient.cpp
    filetransfer/iec61850filetransferclient.cpp
)
set(PARSER_FILES
    import/scdworker.h
    import/excelimportworker.h
    import/excelimportworker.cpp
    ui/asyncutil.h
    import/rcdimportworker.h
    import/rcdimportworker.cpp
    import/scdwriteworker.h
    import/scdwriteworker.cpp
    validate/filevalidationworker.h
    validate/filevalidationworker.cpp
    validate/coherencecheckworker.h
    validate/coherencecheckworker.cpp
    report/excelreportwriter.cpp
)
set(STORE_FILES
    store/channelconfigstore.cpp
    store/configstore.cpp
    store/iedstore.cpp
    store/mappingstore.cpp
    store/mappingrebuild.cpp
    store/mappingrebuild.h
    store/pointtablestore.cpp
    store/pointmatchconfigstore.cpp
    store/projectstore.cpp
)
set(VALIDATE_FILES
    validate/validationstate.h validate/validationstate.cpp
    validate/scdvalidator.cpp
    validate/rcdvalidator.cpp
    validate/mappingvalidator.cpp
    validate/signalreferencecheck.h
    validate/signalreferencecheck.cpp
    validate/pointtablevalidator.cpp
    validate/cimevalidator.cpp
    validate/validatormanager.cpp
)
set(CUSTOM_WIDGET_FILES
    custom_widgets/apptheme.cpp
    custom_widgets/communicationeventwidget.cpp
    custom_widgets/communicationeventwidget.h
    custom_widgets/framepreviewwidget.cpp
    custom_widgets/framepreviewwidget.h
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
    ui/dialogs/filediffdialog.ui
    ui/dialogs/applauncherdialog.ui
    ui/dialogs/iec104serverdialog.ui
    ui/dialogs/iec104clientdialog.ui
    ui/dialogs/iec61850serverdialog.ui
    ui/dialogs/iec61850networkconfigdialog.ui
    ui/dialogs/iec61850clientdialog.ui
    ui/dialogs/filecontentdialog.ui
    ui/dialogs/masteroffsetdialog.ui
    ui/dialogs/logwindow.ui
    ui/dialogs/usermanagerdialog.ui
    ui/dialogs/projecteditdialog.ui
    ui/dialogs/projectmodedialog.ui
    ui/dialogs/mappingmanagerdialog.ui
    ui/dialogs/importscddialog.ui
    ui/dialogs/logindialog.ui
    ui/dialogs/filetransferdialog.ui
    ui/dialogs/networktooldialog.ui
    ui/dialogs/networktoolsettingsdialog.ui
)
set(RESOURCE_FILES
    pointmatchguide.qrc
)

add_executable(pointmatchguide
    WIN32
    ${SRC_FILES}
    ${UI_FILES}
    ${PARSER_FILES}
    ${STORE_FILES}
    ${VALIDATE_FILES}
    ${CUSTOM_WIDGET_FILES}
    ${MODEL_FILES}
    ${SIMU104_FILES}
    ${RESOURCE_FILES}
)

# 接收方接线方案、受控网络事务及主/独立 61850 工具的统一网络编排。
set(RECEIVER_NETWORK_SOURCES
    core/windowsnetworkresourcepolicy.cpp
    app/windowsnetworkbroker.cpp
    app/windowsnetworkstate.cpp
    app/windowsnetworkrows.cpp
    app/windowsreceivernetworkhelper.cpp
    core/linuxnetworkresourcecodec.cpp
    core/receivernetworkplan.cpp
    core/managednetworktransaction.cpp
    app/linuxreceivernetworkhelper.cpp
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
        ${PROJECT_SOURCE_DIR}/core/filetransfer
        ${PROJECT_SOURCE_DIR}/core/networktool
        ${PROJECT_SOURCE_DIR}/filetransfer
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
