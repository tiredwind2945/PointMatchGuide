cmake_minimum_required(VERSION 3.14)
project(PointMatchGuide
    VERSION 0.1
    LANGUAGES CXX
)

# 启用 CTest：使下方各 add_test 可通过 ctest 一键运行（.主程序不受影响）
enable_testing()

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
    Test
    # SerialPort    # IEC103 串口模块暂未启用，待需要时取消注释
)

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
    app/main.cpp
    app/linuxdirectlinkroutehelper.cpp
    app/mainwindow.cpp
    app/privilegedsockettransfer.cpp
    ui/dialogs/importscddialog.cpp
    ui/controllers/importcontroller.cpp
    ui/controllers/validationcontroller.cpp
    ui/controllers/networkconfigcontroller.cpp
    ui/controllers/iec61850networkapplycontroller.cpp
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
    importpage.qrc
    core/projectmode.cpp
core/iec61850dualnetworkpolicy.cpp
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
    core/masterstationpointmatchengine.cpp
    core/masterstationpointmatchengine.h
    store/masterstationpointmatchstore.cpp
    store/masterstationpointmatchstore.h
    store/backendverificationstore.cpp
    store/backendverificationstore.h
    store/sequenceforwardingstore.cpp
    store/sequenceforwardingstore.h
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
    validate/scdvalidator.cpp
    validate/rcdvalidator.cpp
    validate/mappingvalidator.cpp
    validate/pointtablevalidator.cpp
    validate/cimevalidator.cpp
    validate/validatormanager.cpp
)
set(CUSTOM_WIDGET_FILES
    custom_widgets/themepreviewbutton.cpp
    custom_widgets/stepbar.cpp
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
    themepreview.qrc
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

# 接收方接线方案、受控网络事务及主界面编排；与独立工具的 A/B 网络链路分开。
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

# ====================================================================
# IEC 104 客户端冒烟测试（控制台程序，不依赖 GUI）
# 覆盖 TI 表/ASDU 校验/遥控遥调确认 P/N 位/24 位 IOA 等缺陷回归
# ====================================================================
add_executable(pmg_104_smoke
    test/iec104smoketest.cpp
    core/ptmverifier.cpp
)
target_include_directories(pmg_104_smoke PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}/logging
)
target_link_libraries(pmg_104_smoke PRIVATE Qt5::Core Qt5::Network PowerComm::IEC104)
if(WIN32)
    target_link_libraries(pmg_104_smoke PRIVATE ws2_32)
endif()

# ====================================================================
# IEC 104 真实服务端总召冒烟测试（诊断用：直连 104 服务端发总召）
# 用法：pmg_104_gi_test [ip=172.18.87.60] [port=2404] [asdu=1] [waitMs=10000]
# ====================================================================
add_executable(pmg_104_gi_test
    test/iec104gitest.cpp
)
target_include_directories(pmg_104_gi_test PRIVATE
    ${PROJECT_SOURCE_DIR}
)
target_link_libraries(pmg_104_gi_test PRIVATE Qt5::Core Qt5::Network PowerComm::IEC104)
if(WIN32)
    target_link_libraries(pmg_104_gi_test PRIVATE ws2_32)
endif()

# ====================================================================
# 单元测试（控制台程序，接入 CTest；各 add_test 由 enable_testing 启用）
# ====================================================================

# 点类型常量/辅助函数单元测试（评审项4 点类型魔法值抽取的回归）
add_executable(pmg_pointtype_test
    test/pointtypetest.cpp
)
target_include_directories(pmg_pointtype_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_pointtype_test PRIVATE Qt5::Core)
add_test(NAME pointtype COMMAND pmg_pointtype_test)

# 对点模式能力策略单元测试（防止正式模式误加载主站侧功能）
add_executable(pmg_projectmode_test
    test/projectmodetest.cpp
    core/projectmode.cpp
)
target_include_directories(pmg_projectmode_test PRIVATE
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_projectmode_test PRIVATE Qt5::Core)
add_test(NAME projectmode COMMAND pmg_projectmode_test)

# RCD 顺序持久化测试：顺序按点类型隔离、读取稳定且拒绝非法或重复值。
add_executable(pmg_pointtablestore_test
    test/pointtablestoretest.cpp
    store/pointtablestore.cpp
)
target_include_directories(pmg_pointtablestore_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}/store
)
target_link_libraries(pmg_pointtablestore_test PRIVATE Qt5::Core Qt5::Sql)
set_target_properties(pmg_pointtablestore_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME pointtablestore COMMAND pmg_pointtablestore_test)

# 顺序转发按“领域/执行、存储、报告”组织测试源码；保留六个 CTest 分组。
add_executable(pmg_sequenceforwardingtable_test
    test/sequenceforwardingtabletest.cpp
    ui/controllers/sequenceforwardingtable.cpp
    core/sequenceforwarding.cpp)
target_include_directories(pmg_sequenceforwardingtable_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_sequenceforwardingtable_test PRIVATE Qt5::Widgets)
set_target_properties(pmg_sequenceforwardingtable_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME sequenceforwardingtable COMMAND pmg_sequenceforwardingtable_test)
set_tests_properties(sequenceforwardingtable PROPERTIES TIMEOUT 30 LABELS "ui;sequenceforwarding")

# 不启动协议服务：模拟接入状态和报文突发，验证界面限流及点准入即时更新。
add_executable(pmg_iec61850uiburst_test
    test/iec61850uibursttest.cpp
    ui/framepreviewbuffer.cpp
    ui/framepreviewbuffer.h
    models/simu61850model.cpp
    models/simu61850model.h)
target_include_directories(pmg_iec61850uiburst_test PRIVATE
    ${PROJECT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/core ${PROJECT_SOURCE_DIR}/models)
target_link_libraries(pmg_iec61850uiburst_test PRIVATE Qt5::Widgets Qt5::Test PowerComm::Data)
set_target_properties(pmg_iec61850uiburst_test PROPERTIES AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME iec61850uiburst COMMAND pmg_iec61850uiburst_test -o -,txt)
set_tests_properties(iec61850uiburst PROPERTIES TIMEOUT 30 LABELS "ui;integration;smoke")
if(WIN32)
    set_tests_properties(iec61850uiburst PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows")
else()
    set_tests_properties(iec61850uiburst PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

add_executable(pmg_iec61850dataupdaterequest_test
    ${POWERCOMMCORE_SOURCE_DIR}/tests/testiec61850dataupdaterequest.cpp
    ${POWERCOMMCORE_SOURCE_DIR}/src/iec61850/dataupdaterequest.cpp)
target_include_directories(pmg_iec61850dataupdaterequest_test PRIVATE
    ${POWERCOMMCORE_SOURCE_DIR}/src/iec61850)
target_link_libraries(pmg_iec61850dataupdaterequest_test PRIVATE Qt5::Core)
set_target_properties(pmg_iec61850dataupdaterequest_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME iec61850dataupdaterequest COMMAND pmg_iec61850dataupdaterequest_test)
set_tests_properties(iec61850dataupdaterequest PROPERTIES TIMEOUT 30 LABELS "unit;protocol")

add_executable(pmg_sequenceforwardingengine_test
    test/sequenceforwardingenginetest.cpp
    core/sequenceforwardingengine.cpp
    core/sequenceforwardingengine.h
    core/sequenceforwarding.cpp
    core/sequenceforwarding.h
    core/pointmatchtransport.h
)
target_include_directories(pmg_sequenceforwardingengine_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_sequenceforwardingengine_test PRIVATE Qt5::Core)
set_target_properties(pmg_sequenceforwardingengine_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME sequenceforwardingengine COMMAND pmg_sequenceforwardingengine_test --engine)
add_test(NAME sequenceforwardingpolicy COMMAND pmg_sequenceforwardingengine_test --policy)

# Store 单元回归与 Engine/Store 写入失败集成共用源码和目标。
add_executable(pmg_sequenceforwardingstore_test
    test/sequenceforwardingstoretest.cpp
    core/sequenceforwarding.cpp
    core/sequenceforwarding.h
    core/sequenceforwardingengine.cpp
    core/sequenceforwardingengine.h
    core/pointmatchtransport.h
    store/sequenceforwardingstore.cpp
    store/sequenceforwardingstore.h
)
target_include_directories(pmg_sequenceforwardingstore_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}/store
)
target_link_libraries(pmg_sequenceforwardingstore_test PRIVATE Qt5::Core Qt5::Sql)
set_target_properties(pmg_sequenceforwardingstore_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME sequenceforwardingstore COMMAND pmg_sequenceforwardingstore_test --store)
add_test(NAME sequenceforwardingpersistence COMMAND pmg_sequenceforwardingstore_test --persistence)

# 多 Client 报告就绪策略：角色识别、IED 隔离与 RptEna 断开。
add_executable(pmg_iec61850clientreadinesspolicy_test
    test/iec61850clientreadinesspolicytest.cpp
    core/iec61850clientreadinesspolicy.cpp
    core/iec61850clientreadinesspolicy.h
)
target_include_directories(pmg_iec61850clientreadinesspolicy_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_iec61850clientreadinesspolicy_test PRIVATE Qt5::Core Qt5::Network)
set_target_properties(pmg_iec61850clientreadinesspolicy_test PROPERTIES
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME iec61850clientreadinesspolicy COMMAND pmg_iec61850clientreadinesspolicy_test)

# Linux 双直连路由策略：输入校验必须阻断同网卡、同 IP 与不安全网卡名。
add_executable(pmg_linuxdirectlinkroutepolicy_test
    test/linuxdirectlinkroutepolicytest.cpp
    core/iec61850networkvalidation.cpp
    core/linuxdirectlinkroutepolicy.cpp
    core/linuxdirectlinkroutepolicy.h
)
target_include_directories(pmg_linuxdirectlinkroutepolicy_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_linuxdirectlinkroutepolicy_test PRIVATE Qt5::Core Qt5::Network)
set_target_properties(pmg_linuxdirectlinkroutepolicy_test PROPERTIES
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME linuxdirectlinkroutepolicy COMMAND pmg_linuxdirectlinkroutepolicy_test)

# 双直连事务故障注入：不触碰真实网卡，覆盖每个步骤失败后的完整状态恢复。
add_executable(pmg_linuxdirectlinkroutetransaction_test
    test/linuxdirectlinkroutetransactiontest.cpp
    core/linuxdirectlinkroutetransaction.cpp
    core/linuxdirectlinkroutepolicy.cpp
    core/iec61850networkvalidation.cpp
)
target_include_directories(pmg_linuxdirectlinkroutetransaction_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_linuxdirectlinkroutetransaction_test PRIVATE Qt5::Core Qt5::Network)
set_target_properties(pmg_linuxdirectlinkroutetransaction_test PROPERTIES
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME linuxdirectlinkroutetransaction COMMAND pmg_linuxdirectlinkroutetransaction_test)

# Excel/PDF 共用报告测试目标，各自独立执行并使用独立临时目录。
add_executable(pmg_sequenceforwardingreport_test
    test/sequenceforwardingreporttest.cpp
    report/excelreportwriter.cpp
    report/excelreportwriter.h
    core/reportpdfwriter.cpp
    core/reportpdfwriter.h
    core/reportbuilder.h
    core/sequenceforwarding.cpp
    core/sequenceforwarding.h
    core/projectmode.cpp
    core/projectmode.h
)
target_include_directories(pmg_sequenceforwardingreport_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_sequenceforwardingreport_test PRIVATE
    Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Sql QXlsx::QXlsx PowerComm::Data)
set_target_properties(pmg_sequenceforwardingreport_test PROPERTIES
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME sequenceforwardingreport COMMAND pmg_sequenceforwardingreport_test --excel)
add_test(NAME sequenceforwardingpdfreport COMMAND pmg_sequenceforwardingreport_test --pdf)

# 主厂站自动对点核心链路：104 接收、唯一映射、转换与 61850 更新。
add_executable(pmg_masterstationpointmatchengine_test
    test/masterstationpointmatchenginetest.cpp
    core/masterstationpointmatchengine.cpp
    core/pointmatchtransport.h
)
target_include_directories(pmg_masterstationpointmatchengine_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_masterstationpointmatchengine_test PRIVATE Qt5::Core)
set_target_properties(pmg_masterstationpointmatchengine_test PROPERTIES AUTOUIC OFF AUTORCC OFF)
add_test(NAME masterstationpointmatchengine COMMAND pmg_masterstationpointmatchengine_test)

# 104 被动初始化完成标志：严格校验 TI/COT/QOI/CA/IOA，不发送总召。
add_executable(pmg_iec104initializationmarker_test
    test/iec104initializationmarkertest.cpp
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

# 主厂站自动对点运行和点级结果持久化回归。
add_executable(pmg_masterstationpointmatchstore_test
    test/masterstationpointmatchstoretest.cpp
    store/masterstationpointmatchstore.cpp
    core/masterstationpointmatchengine.cpp
    core/pointmatchtransport.h
)
target_include_directories(pmg_masterstationpointmatchstore_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_masterstationpointmatchstore_test PRIVATE Qt5::Core Qt5::Sql)
set_target_properties(pmg_masterstationpointmatchstore_test PROPERTIES AUTOUIC OFF AUTORCC OFF)
add_test(NAME masterstationpointmatchstore COMMAND pmg_masterstationpointmatchstore_test)

# 主厂站自动对点报告纯逻辑：状态归类、暂停口径、运行摘要和专用明细字段。
add_executable(pmg_masterstationreportbuilder_test
    test/masterstationreportbuildertest.cpp
    core/masterstationreportbuilder.cpp
)
target_include_directories(pmg_masterstationreportbuilder_test PRIVATE ${PROJECT_SOURCE_DIR})
# reportbuilder.h 通过 dataparsers.h 使用 PowerCommCore 的公共数据类型；
# 显式链接 Data 目标以继承其跨平台一致的公共头文件搜索路径。
target_link_libraries(pmg_masterstationreportbuilder_test PRIVATE
    Qt5::Core
    Qt5::Sql
    PowerComm::Data
)
set_target_properties(pmg_masterstationreportbuilder_test PROPERTIES AUTOUIC OFF AUTORCC OFF)
add_test(NAME masterstationreportbuilder COMMAND pmg_masterstationreportbuilder_test)

# 核心业务纯逻辑测试：对点值/品质判定、Reference 匹配、后台告警核对。
add_executable(pmg_corelogic_test
    test/corelogictest.cpp
    core/ptmverifier.cpp
    core/refmatcher.cpp
    core/backendverifier.cpp
    core/powerdictmanager.cpp
    core/powerpointenginepro.cpp
)
target_include_directories(pmg_corelogic_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_corelogic_test PRIVATE Qt5::Core Qt5::Concurrent PowerComm::Data)
set_target_properties(pmg_corelogic_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME corelogic COMMAND pmg_corelogic_test)

# 监控后台 CSV 解析测试：临时文件覆盖表头、编码、时间及脏数据。
add_executable(pmg_historyeventparser_test
    test/historyeventparsertest.cpp
)
target_include_directories(pmg_historyeventparser_test PRIVATE
    ${PROJECT_SOURCE_DIR}
)
target_link_libraries(pmg_historyeventparser_test PRIVATE
    Qt5::Core QXlsx::QXlsx PowerComm::Data)
set_target_properties(pmg_historyeventparser_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME historyeventparser COMMAND pmg_historyeventparser_test)

# 自动对点参数存储测试：覆盖默认 200 ms 发送间隔及自定义值持久化。
add_executable(pmg_pointmatchconfigstore_test
    test/pointmatchconfigstoretest.cpp
    store/pointmatchconfigstore.cpp
)
target_include_directories(pmg_pointmatchconfigstore_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}/store
)
target_link_libraries(pmg_pointmatchconfigstore_test PRIVATE Qt5::Core Qt5::Sql)
set_target_properties(pmg_pointmatchconfigstore_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME pointmatchconfigstore COMMAND pmg_pointmatchconfigstore_test)

# 勾选点任务选择回归：覆盖顺序、重复 ID、未知 ID 与空选择。
add_executable(pmg_pointmatchselection_test
    test/pointmatchselectiontest.cpp
)
target_include_directories(pmg_pointmatchselection_test PRIVATE
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_pointmatchselection_test PRIVATE Qt5::Core)
set_target_properties(pmg_pointmatchselection_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME pointmatchselection COMMAND pmg_pointmatchselection_test)

# 提权助手启动参数构造回归：sh 引号转义、pkexec /bin/sh -c 参数结构与错误文本截断。
# Linux（Ubuntu/麒麟）通道建立界面设置网络经该链路提权执行，转义错误会导致设置失败。
add_executable(pmg_privilegedlaunch_test
    test/privilegedlaunchtest.cpp
)
target_include_directories(pmg_privilegedlaunch_test PRIVATE
    ${PROJECT_SOURCE_DIR}
)
# networkhelper.h 依赖 Qt5Network（QHostAddress）
target_link_libraries(pmg_privilegedlaunch_test PRIVATE Qt5::Core Qt5::Network)
set_target_properties(pmg_privilegedlaunch_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME privilegedlaunch COMMAND pmg_privilegedlaunch_test)

# Linux 一次提权启动：Linux 验证 SCM_RIGHTS 正常/异常路径；其他平台执行兼容性编译。
add_executable(pmg_privilegedsockettransfer_test
    test/privilegedsockettransfertest.cpp
    app/privilegedsockettransfer.cpp
)
target_include_directories(pmg_privilegedsockettransfer_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_privilegedsockettransfer_test PRIVATE Qt5::Core)
set_target_properties(pmg_privilegedsockettransfer_test PROPERTIES
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME privilegedsockettransfer COMMAND pmg_privilegedsockettransfer_test)

# 104 通信事件策略：总召只显示起止，普通接收数据在总召外显示。
add_executable(pmg_simu104eventpolicy_test
    test/simu104eventpolicytest.cpp
)
target_include_directories(pmg_simu104eventpolicy_test PRIVATE
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_simu104eventpolicy_test PRIVATE Qt5::Core)
set_target_properties(pmg_simu104eventpolicy_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME simu104eventpolicy COMMAND pmg_simu104eventpolicy_test)

# 主站模拟 RCD 地址策略：覆盖四类点、未知类型和非法点号。
add_executable(pmg_simu104mappingpolicy_test
    test/simu104mappingpolicytest.cpp
)
target_include_directories(pmg_simu104mappingpolicy_test PRIVATE
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_simu104mappingpolicy_test PRIVATE Qt5::Core)
set_target_properties(pmg_simu104mappingpolicy_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME simu104mappingpolicy COMMAND pmg_simu104mappingpolicy_test)

# 主站模拟遥控/遥调命令策略：线上 IOA 换算与在途命令上下文匹配。
add_executable(pmg_simu104commandpolicy_test
    test/simu104commandpolicytest.cpp
)
target_include_directories(pmg_simu104commandpolicy_test PRIVATE
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_simu104commandpolicy_test PRIVATE Qt5::Core)
set_target_properties(pmg_simu104commandpolicy_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME simu104commandpolicy COMMAND pmg_simu104commandpolicy_test)

# 站内远动校核点位策略：通信地址以 RCD 点号为准，不依赖主站 IOA。
add_executable(pmg_stationremotecheckpolicy_test
    test/stationremotecheckpolicytest.cpp
)
target_include_directories(pmg_stationremotecheckpolicy_test PRIVATE
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_stationremotecheckpolicy_test PRIVATE Qt5::Core)
set_target_properties(pmg_stationremotecheckpolicy_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME stationremotecheckpolicy COMMAND pmg_stationremotecheckpolicy_test)

# 站内后台验证持久化：覆盖源时标/接收时刻、日志及同点重复事件结果。
add_executable(pmg_backendverificationstore_test
    test/backendverificationstoretest.cpp
    store/backendverificationstore.cpp
)
target_include_directories(pmg_backendverificationstore_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_backendverificationstore_test PRIVATE Qt5::Core Qt5::Sql)
set_target_properties(pmg_backendverificationstore_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME backendverificationstore COMMAND pmg_backendverificationstore_test)

# 主厂站自动对点行筛选口径：类型/状态下拉与界面文本匹配规则
# （异常口径排除待接收与暂停期间收到，与汇总统计一致）。
add_executable(pmg_masterstationrowfilter_test
    test/masterstationrowfiltertest.cpp
)
target_include_directories(pmg_masterstationrowfilter_test PRIVATE
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_masterstationrowfilter_test PRIVATE Qt5::Core)
set_target_properties(pmg_masterstationrowfilter_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME masterstationrowfilter COMMAND pmg_masterstationrowfilter_test)

# 自动对点分层编译回归：确保业务引擎只依赖通信抽象，UI 适配器接口保持可编译。
add_library(pmg_pointmatch_layer_compile_test OBJECT
    core/pendingfileimport.cpp
    models/importfilestatus.cpp
    ui/controllers/importfilecards.cpp
    ui/importpagewidget.cpp
    ui/importfilerow.cpp
    app/main.cpp
    ${RECEIVER_NETWORK_SOURCES}
    app/mainwindow.cpp
    ui/dialogs/logwindow.h
    ui/dialogs/logwindow.ui
    ui/dialogs/usermanagerdialog.h
    ui/dialogs/usermanagerdialog.ui
    ui/dialogs/projecteditdialog.h
    ui/dialogs/projecteditdialog.ui
    app/linuxdirectlinkroutehelper.cpp
    core/linuxdirectlinkroutetransaction.cpp
    models/scdmodel.h
    validate/filevalidationworker.h
    import/scdworker.h
    import/scdwriteworker.h
    import/rcdimportworker.cpp
    import/rcdimportworker.h
    store/masterstationpointmatchstore.cpp
    store/masterstationpointmatchstore.h
    core/dbmanager.cpp
    core/iec61850dualnetworkpolicy.cpp
    core/iec61850clientreadinesspolicy.cpp
    core/iec61850clientreadinesspolicy.h
    core/linuxdirectlinkroutepolicy.cpp
    core/linuxdirectlinkroutepolicy.h
    core/stationremotecheckengine.cpp
    core/sequenceforwardingengine.cpp
    core/sequenceforwardingengine.h
    core/masterstationpointmatchengine.cpp
    core/masterstationpointmatchengine.h
    core/pointmatchtransport.h
    core/reportbuilder.cpp
    core/masterstationreportbuilder.cpp
    core/reportbuilder.h
    core/reportpdfwriter.cpp
    core/reportpdfwriter.h
    report/excelreportwriter.cpp
    report/excelreportwriter.h
    ui/controllers/pointmatchtransportadapter.cpp
    ui/controllers/pointmatchtransportadapter.h
    ui/controllers/importcontroller.cpp
    ui/controllers/importcontroller.h
    ui/dialogs/filecontentdialog.cpp
    ui/dialogs/filecontentviewstate.cpp
    ui/dialogs/filecontentdialog.h
    ui/dialogs/filecontentdialog.ui
    ui/dialogs/masteroffsetdialog.cpp
    ui/dialogs/masteroffsetdialog.h
    ui/dialogs/masteroffsetdialog.ui
    ui/dialogs/importscddialog.h
    ui/dialogs/importscddialog.ui
    ui/controllers/stationremotecheckcontroller.cpp
    ui/controllers/masterstationpointmatchcontroller.cpp
    ui/controllers/masterstationpointmatchcontroller.h
    ui/controllers/sequenceforwardingcontroller.cpp
    ui/controllers/sequenceforwardingtable.cpp
    ui/controllers/sequenceforwardingtable.h
    ui/controllers/sequenceforwardingcontroller.h
    ui/controllers/reportpagecontroller.cpp
    ui/controllers/reportpagecontroller.h
    ui/controllers/backendverifycontroller.cpp
    ui/controllers/backendverifycontroller.h
    store/backendverificationstore.cpp
    store/backendverificationstore.h
ui/controllers/networkconfigcontroller.cpp
    ui/controllers/iec61850networkapplycontroller.cpp
    ui/controllers/iec61850networkapplycontroller.h
    ui/controllers/linuxdirectlinkroutecontroller.cpp
    ui/controllers/linuxdirectlinkroutecontroller.h
    ui/controllers/channelconfigcontroller.cpp
    ui/controllers/channelconfigcontroller.h
    ui/controllers/simu104controller.cpp
    ui/controllers/simu104controller.h
    ui/controllers/simu61850controller.cpp
    ui/controllers/simu61850controllerupdates.cpp
    ui/controllers/simu61850controllersessions.cpp
    ui/framepreviewbuffer.cpp
    ui/framepreviewbuffer.h
    ui/controllers/simu61850controller.h
    ui/dialogs/iec61850serverdialog.cpp
    ui/dialogs/iec61850serverdialog.h
    ui/dialogs/iec61850serverdialog.ui
    ui/dialogs/iec61850networkconfigdialog.cpp
    ui/dialogs/iec61850networkconfigdialog.h
    ui/dialogs/iec61850networkconfigdialog.ui
    custom_widgets/iec61850networkconfigwidget.cpp
    custom_widgets/iec61850networkconfigwidget.h
    custom_widgets/iec61850networkconfigwidget.ui
    core/iec61850networkvalidation.cpp
    core/iec61850networkvalidation.h
    core/iec61850networkrequestbuilder.cpp
    core/iec61850networkrequestbuilder.h
    core/iec61850networktypes.h
    models/columnfilterproxymodel.cpp
    custom_widgets/filterheaderview.cpp
    models/simu104model.cpp
    models/simu104model.h
    models/simu104filterproxy.cpp
    models/simu104filterproxy.h
    models/simu61850model.cpp
    models/simu61850modelload.cpp
    models/simu61850model.h
    models/simu61850pointloader.h
    models/simu61850filterproxy.cpp
    models/simu61850filterproxy.h
    core/iec61850receiverconfig.cpp
    ui/iec61850receiverconfigwidget.cpp
    ui/iec61850receiverconfigwidget.h
    ui/iec61850receiverconfigwidget.ui
    core/filetransfer/remotefileinfo.cpp
    core/filetransfer/remotefileinfo.h
    core/filetransfer/fileformatutil.cpp
    core/filetransfer/fileformatutil.h
    core/filetransfer/filetransferstatemachine.cpp
    core/filetransfer/filetransferstatemachine.h
    filetransfer/ifiletransferclient.cpp
    filetransfer/ifiletransferclient.h
    filetransfer/filetransferfactory.cpp
    filetransfer/filetransferfactory.h
    filetransfer/iec104filetransferclient.cpp
    filetransfer/iec104filetransferclient.h
    filetransfer/iec61850filetransferclient.cpp
    filetransfer/iec61850filetransferclient.h
    ui/controllers/filetransfercontroller.cpp
    ui/controllers/filetransfercontroller.h
    ui/dialogs/filetransferdialog.cpp
    ui/dialogs/filetransferdialog.h
    ui/dialogs/filetransferdialog.ui
    app/mainwindow.ui
)
target_include_directories(pmg_pointmatch_layer_compile_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}/core/filetransfer
    ${PROJECT_SOURCE_DIR}/app
    ${PROJECT_SOURCE_DIR}/ui/controllers
    ${PROJECT_SOURCE_DIR}/models
    ${PROJECT_SOURCE_DIR}/ui
    ${PROJECT_SOURCE_DIR}/ui/dialogs
    ${PROJECT_SOURCE_DIR}/custom_widgets
    ${PROJECT_SOURCE_DIR}/custom_widgets/modeslideshow
    ${PROJECT_SOURCE_DIR}/filetransfer
)
target_link_libraries(pmg_pointmatch_layer_compile_test PRIVATE
    Qt5::Concurrent
    Qt5::Core Qt5::Widgets Qt5::Svg Qt5::Sql Qt5::Network QXlsx::QXlsx
    PowerComm::IEC104 PowerComm::IEC61850 PowerComm::Data)

# RCD 解析回归：覆盖遥控、遥调、空区段及未知区段。
add_executable(pmg_rcdparser_test
    test/rcdparsertest.cpp
)
target_include_directories(pmg_rcdparser_test PRIVATE
    ${PROJECT_SOURCE_DIR}
)
target_link_libraries(pmg_rcdparser_test PRIVATE Qt5::Core PowerComm::Data)
set_target_properties(pmg_rcdparser_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME rcdparser COMMAND pmg_rcdparser_test)

# SCD 校验器规则级测试：直接构造解析结果，避免与 XML 解析职责耦合。
add_executable(pmg_scdvalidator_test
    test/scdvalidatortest.cpp
    validate/scdvalidator.cpp
)
target_include_directories(pmg_scdvalidator_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/models
    ${PROJECT_SOURCE_DIR}/validate
)
target_link_libraries(pmg_scdvalidator_test PRIVATE
    Qt5::Core Qt5::Xml PowerComm::DataModel)
set_target_properties(pmg_scdvalidator_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME scdvalidator COMMAND pmg_scdvalidator_test)

# Store 层集成测试：临时 SQLite 库覆盖配置与工程文件流程。
add_executable(pmg_storeintegration_test
    test/storeintegrationtest.cpp
    store/configstore.cpp
    store/pointtablestore.cpp
    store/projectstore.cpp
)
target_include_directories(pmg_storeintegration_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}/store
)
target_link_libraries(pmg_storeintegration_test PRIVATE Qt5::Core Qt5::Sql)
set_target_properties(pmg_storeintegration_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME storeintegration COMMAND pmg_storeintegration_test)
add_subdirectory(test/dbmanagerlifecycle)
add_subdirectory(test/importux)
add_subdirectory(test/sequenceforwardingselection)

# Qt Widgets 主要业务测试：映射管理 Model/Proxy 与工程模式选择对话框。
add_executable(pmg_uibusiness_test
    test/uibusinesstest.cpp
    models/mappingmodel.cpp
    models/columnfilterproxymodel.cpp
    models/mappingfilterproxy.cpp
    core/projectmode.cpp
    ui/dialogs/projectmodedialog.cpp
    ui/dialogs/projectmodedialog.ui
    ui/dialogs/projecteditdialog.cpp
    ui/dialogs/projecteditdialog.ui
    custom_widgets/modeslideshow/modecard.cpp
    custom_widgets/modeslideshow/modeslideshow.cpp
    pointmatchguide.qrc
)
target_include_directories(pmg_uibusiness_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}/models
    ${PROJECT_SOURCE_DIR}/ui/dialogs
    ${PROJECT_SOURCE_DIR}/custom_widgets
    ${PROJECT_SOURCE_DIR}/custom_widgets/modeslideshow
)
target_link_libraries(pmg_uibusiness_test PRIVATE
    Qt5::Core
    Qt5::Gui
    Qt5::Widgets
    Qt5::Xml
    Qt5::Test
    PowerComm::Data
)
add_test(NAME uibusiness COMMAND pmg_uibusiness_test)

# IEC 61850 客户端界面回归：覆盖跨域旧变量隔离、列表失败的数据保留、
# SCD 描述/IED 映射注入、报告值回填与类型/关键字过滤。
add_executable(pmg_iec61850clientdialog_test
    test/iec61850clientdialogtest.cpp
    ui/dialogs/iec61850clientdialog.cpp
    ui/dialogs/iec61850clientdialog.ui
)
target_include_directories(pmg_iec61850clientdialog_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/ui
    ${PROJECT_SOURCE_DIR}/ui/dialogs
    ${PROJECT_SOURCE_DIR}/models
)
target_link_libraries(pmg_iec61850clientdialog_test PRIVATE
    Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Network Qt5::Xml Qt5::Test
    PowerComm::IEC61850Client PowerComm::Data)
add_test(NAME iec61850clientdialog COMMAND pmg_iec61850clientdialog_test)

# IEC 61850 InformationReport 解码单元测试：
# 以真实服务端抓包帧为基准，覆盖 BRCB 数据集报告/简单报告/异常输入。
add_executable(pmg_iec61850reportdecoder_test
    test/iec61850reportdecodertest.cpp
)
target_include_directories(pmg_iec61850reportdecoder_test PRIVATE
    ${PROJECT_SOURCE_DIR}
)
target_link_libraries(pmg_iec61850reportdecoder_test PRIVATE
    Qt5::Core Qt5::Network Qt5::Test PowerComm::IEC61850Client)
add_test(NAME iec61850reportdecoder COMMAND pmg_iec61850reportdecoder_test)

# IEC 61850 服务端模拟界面纯逻辑测试：点表过滤谓词与自动模拟取值算法
# （header-only helper，不依赖 61850 协议栈与 Widgets）
add_executable(pmg_iec61850simuhelper_test
    test/iec61850simuhelpertest.cpp
)
target_include_directories(pmg_iec61850simuhelper_test PRIVATE
    ${PROJECT_SOURCE_DIR}/ui/dialogs
    ${PROJECT_SOURCE_DIR}/models
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}
)
target_link_libraries(pmg_iec61850simuhelper_test PRIVATE
    Qt5::Core Qt5::Test PowerComm::Data)
add_test(NAME iec61850simuhelper COMMAND pmg_iec61850simuhelper_test)

# 真正的跨线程监控和慢日志回归，不监听现场端口。
add_executable(pmg_iec61850traffic_test
    test/iec61850traffictest.cpp)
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

add_executable(pmg_asynclogwriter_test
    test/asynclogwritertest.cpp logging/asynclogwriter.cpp logging/logmanager.cpp)
target_include_directories(pmg_asynclogwriter_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_asynclogwriter_test PRIVATE Qt5::Core Qt5::Test Threads::Threads)
set_target_properties(pmg_asynclogwriter_test PROPERTIES AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME asynclogwriter COMMAND pmg_asynclogwriter_test)
set_tests_properties(asynclogwriter PROPERTIES TIMEOUT 30 LABELS "logging;integration;stress")

# IEC 61850 Server 公共门面：总召摘要信号须能被页面安全订阅。
add_executable(pmg_iec61850serverfacade_test
    test/iec61850serverfacadetest.cpp
)
target_include_directories(pmg_iec61850serverfacade_test PRIVATE
    ${PROJECT_SOURCE_DIR}
)
target_link_libraries(pmg_iec61850serverfacade_test PRIVATE
    Qt5::Core Qt5::Network Qt5::Xml Qt5::Test PowerComm::IEC61850Server
)
add_test(NAME iec61850serverfacade COMMAND pmg_iec61850serverfacade_test)

# 映射重建单元测试（评审项5 跨 worker 公共流程重构的回归）
# 用临时 SQLite 文件库执行 RCD→SCD→主站重建并校验结果；
# 遥控/遥调名称相似度匹配（Control）依赖词典资源且属启发式，不在确定性单测覆盖。
# 注意：运行本测试需要 QSQLITE 驱动插件可加载（ctest 前先 windeployqt 部署）。
add_executable(pmg_mappingrebuild_test
    test/mappingrebuildtest.cpp
    store/mappingstore.cpp
    store/pointtablestore.cpp
    store/iedstore.cpp
    store/mappingrebuild.cpp
    core/refmatcher.cpp
    core/powerdictmanager.cpp
    core/powerpointenginepro.cpp
    pointmatchguide.qrc
)
target_include_directories(pmg_mappingrebuild_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}/store
)
target_link_libraries(pmg_mappingrebuild_test PRIVATE
    Qt5::Core
    Qt5::Sql
    Qt5::Concurrent
)
add_test(NAME mappingrebuild COMMAND pmg_mappingrebuild_test)

# RCD 核心一致性规则：覆盖完整链、缺 SCD、缺主站、合成点、类型冲突和人工确认。
add_executable(pmg_coherencecheckworker_test
    test/coherencecheckworkertest.cpp
    validate/coherencecheckworker.h
    validate/coherencecheckworker.cpp
    core/refmatcher.cpp
    core/powerdictmanager.cpp
    core/powerpointenginepro.cpp
    pointmatchguide.qrc
)
target_include_directories(pmg_coherencecheckworker_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}/validate
)
target_link_libraries(pmg_coherencecheckworker_test PRIVATE Qt5::Core Qt5::Concurrent)
set_target_properties(pmg_coherencecheckworker_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC ON)
add_test(NAME coherencecheckworker COMMAND pmg_coherencecheckworker_test)

# 既有冒烟测试接入 CTest
add_test(NAME iec104_smoke COMMAND pmg_104_smoke)

# SCD 版本/谱系解析单元测试（Edition 判定 / 厂商混合标记 / 校验 Warning）
add_executable(pmg_scdversion_test
    test/scdversiontest.cpp
)
target_include_directories(pmg_scdversion_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/models
)
target_link_libraries(pmg_scdversion_test PRIVATE
    Qt5::Core Qt5::Xml PowerComm::Data)
add_test(NAME scdversion COMMAND pmg_scdversion_test)

# ModeSlideShow 轮播选择器：布局计算、模式管理、索引切换。
add_executable(pmg_modeslideshow_test
    test/modeslideshowtest.cpp
    custom_widgets/modeslideshow/modecard.cpp
    custom_widgets/modeslideshow/modeslideshow.cpp
)
target_include_directories(pmg_modeslideshow_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/custom_widgets
    ${PROJECT_SOURCE_DIR}/custom_widgets/modeslideshow
)
target_link_libraries(pmg_modeslideshow_test PRIVATE
    Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Test)
set_target_properties(pmg_modeslideshow_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME modeslideshow COMMAND pmg_modeslideshow_test)

# 逐列过滤代理基类：单列/多列条件、大小写、空白修剪与边界输入。
add_executable(pmg_columnfilter_test
    test/columnfiltertest.cpp
    models/columnfilterproxymodel.cpp
)
target_include_directories(pmg_columnfilter_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/models
)
target_link_libraries(pmg_columnfilter_test PRIVATE Qt5::Core Qt5::Test)
set_target_properties(pmg_columnfilter_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME columnfilter COMMAND pmg_columnfilter_test)

# 过滤表头：清空时发出空条件，以及字体缩放后的高度自适应。
add_executable(pmg_filterheader_test
    test/filterheaderviewtest.cpp
    custom_widgets/filterheaderview.cpp
)
target_include_directories(pmg_filterheader_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/custom_widgets
)
target_link_libraries(pmg_filterheader_test PRIVATE
    Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Test)
set_target_properties(pmg_filterheader_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME filterheader COMMAND pmg_filterheader_test)

# 文件传输核心逻辑单元测试：状态机、按钮矩阵、格式化工具。
add_executable(pmg_filetransfercore_test
    test/filetransfercoretest.cpp
    core/filetransfer/remotefileinfo.cpp
    core/filetransfer/fileformatutil.cpp
    core/filetransfer/filetransferstatemachine.cpp
)
target_include_directories(pmg_filetransfercore_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_filetransfercore_test PRIVATE Qt5::Core)
set_target_properties(pmg_filetransfercore_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME filetransfercore COMMAND pmg_filetransfercore_test)

# 文件传输生命周期回归：连接中关闭时必须安全停止协议线程并释放客户端。
add_executable(pmg_filetransferlifecycle_test
    test/filetransferlifecycletest.cpp
    core/filetransfer/remotefileinfo.cpp
    core/filetransfer/filetransferstatemachine.cpp
    filetransfer/ifiletransferclient.cpp
    filetransfer/filetransferfactory.cpp
    filetransfer/iec104filetransferclient.cpp
    filetransfer/iec61850filetransferclient.cpp
    ui/controllers/filetransfercontroller.cpp
)
target_include_directories(pmg_filetransferlifecycle_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}/filetransfer
)
target_link_libraries(pmg_filetransferlifecycle_test PRIVATE Qt5::Core Qt5::Network)
set_target_properties(pmg_filetransferlifecycle_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME filetransferlifecycle COMMAND pmg_filetransferlifecycle_test)

# 网络排障输入策略：覆盖 IPv4、域名、IPv6 边界及命令注入文本。
add_executable(pmg_networktoolvalidation_test
    test/networktoolvalidationtest.cpp
    core/networktool/networktoolvalidation.cpp
)
target_include_directories(pmg_networktoolvalidation_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_networktoolvalidation_test PRIVATE Qt5::Core Qt5::Network Qt5::Test)
set_target_properties(pmg_networktoolvalidation_test PROPERTIES AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME networktoolvalidation COMMAND pmg_networktoolvalidation_test)

# IEC 61850 A/B 双网纯策略：配置完整性、地址归属冲突和重叠地址边界。
add_executable(pmg_iec61850dualnetworkpolicy_test
    test/iec61850dualnetworkpolicytest.cpp
    core/iec61850dualnetworkpolicy.cpp
)
target_include_directories(pmg_iec61850dualnetworkpolicy_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_iec61850dualnetworkpolicy_test PRIVATE Qt5::Core Qt5::Network Qt5::Test)
set_target_properties(pmg_iec61850dualnetworkpolicy_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME iec61850dualnetworkpolicy COMMAND pmg_iec61850dualnetworkpolicy_test)

# IEC 61850 服务网络输入校验：覆盖正常、边界和异常 IPv4/掩码/双网配置。
add_executable(pmg_iec61850receiverconfig_test
    test/iec61850receiverconfigtest.cpp
    core/receivernetworkplan.cpp
    core/iec61850receiverconfig.cpp
    core/iec61850networkvalidation.cpp
    core/iec61850clientreadinesspolicy.cpp
    ui/iec61850receiverconfigwidget.cpp
    ui/iec61850receiverconfigwidget.h
    ui/iec61850receiverconfigwidget.ui
    custom_widgets/iec61850networkconfigwidget.cpp
    custom_widgets/iec61850networkconfigwidget.h
    custom_widgets/iec61850networkconfigwidget.ui
)
target_include_directories(pmg_iec61850receiverconfig_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_iec61850receiverconfig_test PRIVATE
    Qt5::Widgets Qt5::Network Qt5::Test)
set_target_properties(pmg_iec61850receiverconfig_test PROPERTIES
    AUTOMOC ON AUTOUIC ON AUTORCC OFF)
add_test(NAME iec61850receiverconfig COMMAND pmg_iec61850receiverconfig_test)

# 假网络后端覆盖切换、恢复、中断及写后失败，不修改宿主机网卡。
add_executable(pmg_receivernetworktransaction_test
    core/linuxnetworkresourcecodec.cpp
    test/receivernetworktransactiontest.cpp
    core/managednetworktransaction.cpp
    core/receivernetworkplan.cpp
    core/iec61850receiverconfig.cpp
    core/iec61850networkvalidation.cpp
)
target_include_directories(pmg_receivernetworktransaction_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_receivernetworktransaction_test PRIVATE Qt5::Core Qt5::Network Qt5::Test)
set_target_properties(pmg_receivernetworktransaction_test PROPERTIES AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME receivernetworktransaction COMMAND pmg_receivernetworktransaction_test)
set_tests_properties(receivernetworktransaction PROPERTIES TIMEOUT 30 LABELS "unit;integration")

# Windows 原生后端链接检查、只读系统冒烟及假后端事务回归；绝不配置测试机网卡。
add_executable(pmg_windowsreceivernetwork_test
    test/windowsreceivernetworktest.cpp
    app/windowsnetworkbroker.cpp
    app/windowsnetworkstate.cpp
    app/windowsnetworkrows.cpp
    app/windowsreceivernetworkhelper.cpp
    core/windowsnetworkresourcepolicy.cpp
    core/managednetworktransaction.cpp
    core/receivernetworkplan.cpp
    core/iec61850receiverconfig.cpp
    core/iec61850networkvalidation.cpp
)
target_include_directories(pmg_windowsreceivernetwork_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_windowsreceivernetwork_test PRIVATE Qt5::Core Qt5::Network Qt5::Test)
if(WIN32)
    target_link_libraries(pmg_windowsreceivernetwork_test PRIVATE ws2_32 iphlpapi advapi32 shell32)
endif()
set_target_properties(pmg_windowsreceivernetwork_test PROPERTIES AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME windowsreceivernetwork COMMAND pmg_windowsreceivernetwork_test)
set_tests_properties(windowsreceivernetwork PROPERTIES TIMEOUT 30 LABELS "unit;integration;smoke;read-only")

# 显式 opt-in 的隔离 namespace 冒烟；默认跳过，不操作宿主机网络。
add_executable(pmg_linuxreceivernetwork_smoke
    core/linuxnetworkresourcecodec.cpp
    test/linuxreceivernetworksmoketest.cpp
    app/linuxreceivernetworkhelper.cpp
    core/managednetworktransaction.cpp
    core/receivernetworkplan.cpp
    core/iec61850receiverconfig.cpp
    core/iec61850networkvalidation.cpp
)
target_include_directories(pmg_linuxreceivernetwork_smoke PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_linuxreceivernetwork_smoke PRIVATE Qt5::Core Qt5::Network)
set_target_properties(pmg_linuxreceivernetwork_smoke PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME linuxreceivernetwork_smoke COMMAND pmg_linuxreceivernetwork_smoke)
set_tests_properties(linuxreceivernetwork_smoke PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77 LABELS "smoke;linux;opt-in")

add_executable(pmg_iec61850networkvalidation_test
    test/iec61850networkvalidationtest.cpp
    core/iec61850networkvalidation.cpp
)
target_include_directories(pmg_iec61850networkvalidation_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_iec61850networkvalidation_test PRIVATE
    Qt5::Core Qt5::Network Qt5::Test)
set_target_properties(pmg_iec61850networkvalidation_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME iec61850networkvalidation COMMAND pmg_iec61850networkvalidation_test)

# 独立工具网络弹窗 UI 回归：A/B 网切换必须保存离开侧输入并载入目标侧。
add_executable(pmg_iec61850networkconfigdialog_test
    test/iec61850networkconfigdialogtest.cpp
    ui/dialogs/iec61850networkconfigdialog.cpp
    ui/dialogs/iec61850networkconfigdialog.ui
    custom_widgets/iec61850networkconfigwidget.cpp
    custom_widgets/iec61850networkconfigwidget.ui
    core/iec61850networkvalidation.cpp
)
target_include_directories(pmg_iec61850networkconfigdialog_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_iec61850networkconfigdialog_test PRIVATE
    Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Network Qt5::Test)
if(WIN32)
    target_link_libraries(pmg_iec61850networkconfigdialog_test PRIVATE ws2_32 iphlpapi)
endif()
set_target_properties(pmg_iec61850networkconfigdialog_test PROPERTIES
    AUTOMOC ON AUTOUIC ON AUTORCC OFF)
add_test(NAME iec61850networkconfigdialog COMMAND pmg_iec61850networkconfigdialog_test)

# IEC 61850 网络请求构建纯逻辑：主 IP 取界面填写值、IED 侧 IP 作副 IP、
# 单网/双网分支与去重，主页面与独立服务端共用。
add_executable(pmg_iec61850networkrequestbuilder_test
    test/iec61850networkrequestbuildertest.cpp
    core/iec61850networkrequestbuilder.cpp
)
target_include_directories(pmg_iec61850networkrequestbuilder_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_iec61850networkrequestbuilder_test PRIVATE
    Qt5::Core Qt5::Test)
set_target_properties(pmg_iec61850networkrequestbuilder_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME iec61850networkrequestbuilder COMMAND pmg_iec61850networkrequestbuilder_test)

add_executable(pmg_channelconfigstoredualnetwork_test
    test/channelconfigstoredualnetworktest.cpp
    store/channelconfigstore.cpp
    core/iec61850receiverconfig.cpp
    core/iec61850networkvalidation.cpp
)
target_include_directories(pmg_channelconfigstoredualnetwork_test PRIVATE
    ${PROJECT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/core ${PROJECT_SOURCE_DIR}/store)
target_link_libraries(pmg_channelconfigstoredualnetwork_test PRIVATE
    Qt5::Core Qt5::Sql Qt5::Network)
set_target_properties(pmg_channelconfigstoredualnetwork_test PROPERTIES
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME channelconfigstoredualnetwork COMMAND pmg_channelconfigstoredualnetwork_test)

add_executable(pmg_excelimportoffset_test
    test/excelimportoffsettest.cpp
    import/excelimportworker.cpp
    store/pointtablestore.cpp
    store/mappingstore.cpp
    store/iedstore.cpp
    ui/dialogs/masteroffsetdialog.cpp
    ui/dialogs/masteroffsetdialog.ui
)
target_include_directories(pmg_excelimportoffset_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}/store
    ${PROJECT_SOURCE_DIR}/import
    ${PROJECT_SOURCE_DIR}/ui/dialogs
    ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(pmg_excelimportoffset_test PRIVATE
    PowerComm::Data
    QXlsx
    Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Sql)
set_target_properties(pmg_excelimportoffset_test PROPERTIES
    AUTOMOC ON AUTOUIC ON AUTORCC OFF)
add_test(NAME excelimportoffset COMMAND pmg_excelimportoffset_test)

# 网络排障分层编译回归：验证 Controller、对话框、AutoUIC/MOC 的接口一致性。
add_library(pmg_networktool_compile_test OBJECT
    core/networktool/networktoolservices.h
    core/networktool/networktoolvalidation.cpp
    ui/controllers/networktoolcontroller.cpp
    ui/controllers/networktoolcontroller.h
    ui/dialogs/networktooldialog.cpp
    ui/dialogs/networktooldialog.h
    ui/dialogs/networktooldialog.ui
    ui/dialogs/networktoolsettingsdialog.cpp
    ui/dialogs/networktoolsettingsdialog.h
    ui/dialogs/networktoolsettingsdialog.ui
)
target_include_directories(pmg_networktool_compile_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/ui/controllers
    ${PROJECT_SOURCE_DIR}/ui/dialogs
)
target_link_libraries(pmg_networktool_compile_test PRIVATE
    Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Network)
set_target_properties(pmg_networktool_compile_test PROPERTIES AUTOMOC ON AUTOUIC ON AUTORCC OFF)

# 为本地与 CI 运行提供稳定的分类和失败上限。协议冒烟涉及异步服务启动，
# 超时单独放宽；纯逻辑测试应在较短时间内完成。
set_tests_properties(
    pointtype projectmode pointtablestore sequenceforwardingengine sequenceforwardingstore sequenceforwardingreport corelogic historyeventparser scdvalidator storeintegration
    mappingrebuild scdversion iec61850clientdialog masterstationrowfilter
    modeslideshow columnfilter filterheader filetransfercore filetransferlifecycle
networktoolvalidation iec61850networkvalidation iec61850networkrequestbuilder
    PROPERTIES TIMEOUT 30 LABELS "unit"
)
set_tests_properties(sequenceforwardingengine sequenceforwardingpolicy sequenceforwardingstore
    PROPERTIES TIMEOUT 30 LABELS "unit;sequenceforwarding")
set_tests_properties(sequenceforwardingpersistence
    PROPERTIES TIMEOUT 30 LABELS "integration;sequenceforwarding")
set_tests_properties(sequenceforwardingreport sequenceforwardingpdfreport
    PROPERTIES TIMEOUT 30 LABELS "smoke;report;sequenceforwarding")
# 报告只绘制到文件，不显示窗口；Windows 使用已部署的 qwindows 插件。
if(WIN32)
    set_tests_properties(sequenceforwardingreport sequenceforwardingpdfreport sequenceforwardingtable
        PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows")
else()
    set_tests_properties(sequenceforwardingreport sequenceforwardingpdfreport sequenceforwardingtable
        PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
set_tests_properties(iec104_smoke PROPERTIES TIMEOUT 60 LABELS "smoke;protocol")
set_tests_properties(uibusiness PROPERTIES
    TIMEOUT 30
    LABELS "ui;model"
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
)
set_tests_properties(modeslideshow PROPERTIES
    TIMEOUT 30
    LABELS "ui;widget"
    ENVIRONMENT "QT_QPA_PLATFORM=windows"
)
set_tests_properties(filterheader PROPERTIES
    TIMEOUT 30
    LABELS "ui;widget"
    ENVIRONMENT "QT_QPA_PLATFORM=windows"
)
if(WIN32)
    # 当前 Qt 5 Windows 部署仅包含 qwindows 平台插件，offscreen 会卡在初始化。
    set_tests_properties(iec61850clientdialog PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=windows;QT_QPA_PLATFORM_PLUGIN_PATH=${DEP_ROOT}/bin/platforms"
    )
    set_tests_properties(iec61850networkconfigdialog iec61850receiverconfig PROPERTIES
        TIMEOUT 30 LABELS "ui;widget"
        ENVIRONMENT "QT_QPA_PLATFORM=windows;QT_QPA_PLATFORM_PLUGIN_PATH=${DEP_ROOT}/bin/platforms"
    )
else()
    set_tests_properties(iec61850clientdialog PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
    set_tests_properties(iec61850networkconfigdialog iec61850receiverconfig PROPERTIES
        TIMEOUT 30 LABELS "ui;widget"
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
endif()

# 左右网络控件与方案生成在同一回归内联动验证，保留上面的 UI 平台设置。
set_property(TEST iec61850receiverconfig APPEND PROPERTY LABELS integration)

# 构建树直接运行数据库测试时，QSQLITE 尚未由 windeployqt 复制到输出目录。
# 从 Qt5_DIR 推导原始插件目录，保证测试不依赖打包步骤。
get_filename_component(_qt5_root "${Qt5_DIR}/../../.." ABSOLUTE)
set(_qt5_plugin_dir "${_qt5_root}/plugins")
if(EXISTS "${_qt5_plugin_dir}")
    set_tests_properties(mappingrebuild storeintegration sequenceforwardingstore sequenceforwardingpersistence PROPERTIES
        ENVIRONMENT "QT_PLUGIN_PATH=${_qt5_plugin_dir}"
    )
endif()



# Theme preview UI tests can also be built as a standalone test project.
add_subdirectory(test/themepreview)
