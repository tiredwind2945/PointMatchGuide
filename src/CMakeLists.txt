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
    ${CMAKE_CURRENT_SOURCE_DIR}/app
    ${CMAKE_CURRENT_SOURCE_DIR}/ui/dialogs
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

# ====================================================================
# QXlsx 依赖：
#   Windows/Linux：统一直接编译 3rdparty/QXlsx 源码
#   （不再区分平台使用预编译库，保证开发环境与部署机一致）
# ====================================================================
set(QXLSX_SOURCE_DIR "" CACHE PATH "QXlsx 源码根目录")
if(NOT QXLSX_SOURCE_DIR)
    set(QXLSX_SOURCE_DIR "${PROJECT_SOURCE_DIR}/../3rdparty/QXlsx")
endif()
if(NOT EXISTS "${QXLSX_SOURCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR
        "未找到 QXlsx 源码（${QXLSX_SOURCE_DIR}）。\n"
        "请通过 -DQXLSX_SOURCE_DIR=... 指定 QXlsx 源码根目录。")
endif()
# 本机同时装有 Qt6，必须固定 QXlsx 使用 Qt5，避免 ABI 不匹配
set(QT_VERSION_MAJOR 5)
add_subdirectory(${QXLSX_SOURCE_DIR} ${CMAKE_BINARY_DIR}/qxlsx)

# ====================================================================
# IEC 61850 仿真内核
#   mmslite   —— SISCO MMSLite 协议栈（纯 C，静态库）
#   mmssrv    —— MMS Server Qt 封装（原 IECmmssrv）
#   p61850srv —— 61850 服务器核心：P6 模型/报告/遥控（原 IEC61850srv）
# 业务层通过 src/iec61850 的 Facade 访问，不直接接触本层。
# ====================================================================
add_subdirectory(${PROJECT_SOURCE_DIR}/../3rdparty/61850/mmslite   ${CMAKE_BINARY_DIR}/mmslite)
add_subdirectory(${PROJECT_SOURCE_DIR}/../3rdparty/61850/mmssrv    ${CMAKE_BINARY_DIR}/mmssrv)
add_subdirectory(${PROJECT_SOURCE_DIR}/../3rdparty/61850/p61850srv ${CMAKE_BINARY_DIR}/p61850srv)

# ====================================================================
# IEC 60870-5-104 协议栈：lib60870-C 2.4.0（主站侧，静态库）
#   - 关闭其自带示例/测试，避免与主工程测试目标冲突
#   - 仅使用 CS104_Connection threadless 模式（TCP/APCI 序号/T1/T2/T3/
#     TESTFR 心跳均由库处理），业务侧通过 Iec104Worker 封装访问
#   - 静态库目标名为 lib60870；共享库目标 lib60870-shared 一并生成
#     （输出到 DEP_ROOT/bin，与既有 DLL 无命名冲突）
# ====================================================================
set(BUILD_EXAMPLES OFF CACHE BOOL "lib60870 examples" FORCE)
set(BUILD_TESTS OFF CACHE BOOL "lib60870 tests" FORCE)
set(BUILD_HAL ON CACHE BOOL "lib60870 HAL" FORCE)
set(BUILD_COMMON ON CACHE BOOL "lib60870 common" FORCE)
add_subdirectory(${PROJECT_SOURCE_DIR}/../3rdparty/lib60870 ${CMAKE_BINARY_DIR}/lib60870)

# lib60870-C 上游会同时构建静态库 lib60870 与共享库 lib60870-shared（DLL）。
# 共享库的导入库（import library）默认输出到 CMAKE_ARCHIVE_OUTPUT_DIRECTORY
# （即 DEP_ROOT/lib/release），与静态库 lib60870.lib 同名，导致 Ninja 报错
# "multiple rules generate D:/dep/lib/release/lib60870.lib"。
# 主工程仅链接静态库 lib60870，这里把共享库的导入库重定向到独立目录
# DEP_ROOT/lib/import，消除同名冲突（DLL 仍输出到 DEP_ROOT/bin）。
if(TARGET lib60870-shared)
    set_target_properties(lib60870-shared PROPERTIES
        ARCHIVE_OUTPUT_DIRECTORY "${DEP_ROOT}/lib/import"
        ARCHIVE_OUTPUT_DIRECTORY_RELEASE "${DEP_ROOT}/lib/import"
    )
endif()

# 源代码文件（按目录分层：app=入口/主窗，core=业务服务，ui/controllers=页面控制器，ui/dialogs=对话框）
set(SRC_FILES
    app/main.cpp
    app/mainwindow.cpp
    ui/dialogs/importscddialog.cpp
    ui/controllers/importcontroller.cpp
    ui/controllers/validationcontroller.cpp
    ui/controllers/networkconfigcontroller.cpp
    ui/controllers/channelconfigcontroller.cpp
    ui/controllers/simu104controller.cpp
    ui/controllers/simu61850controller.cpp
    ui/controllers/stationremotecheckcontroller.cpp
    ui/controllers/pointmatchtransportadapter.cpp
    ui/controllers/masterstationpointmatchcontroller.cpp
    ui/controllers/backendverifycontroller.cpp
    ui/controllers/reportpagecontroller.cpp
    core/powerdictmanager.cpp
    core/powerpointenginepro.cpp
    core/dbmanager.cpp
    core/projectmanager.cpp
    core/projectmode.cpp
    core/ptmverifier.cpp
    core/pointmatchtransport.h
    core/stationremotecheckengine.cpp
    core/masterstationpointmatchengine.cpp
    core/masterstationpointmatchengine.h
    store/masterstationpointmatchstore.cpp
    store/masterstationpointmatchstore.h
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
    ui/dialogs/filediffdialog.cpp
    ui/dialogs/applauncherdialog.cpp
    ui/dialogs/iec104serverdialog.cpp
    ui/dialogs/iec104clientdialog.cpp
    ui/dialogs/iec61850serverdialog.cpp
    ui/dialogs/iec61850clientdialog.cpp
    logging/logcategories.cpp
    logging/logmanager.cpp
    ui/dialogs/logwindow.cpp
)
set(PARSER_FILES
    parser/scdworker.h
    parser/excelimportworker.h
    parser/excelimportworker.cpp
    ui/asyncutil.h
    parser/rcdimportworker.h
    parser/rcdimportworker.cpp
    parser/scdwriteworker.h
    parser/scdwriteworker.cpp
    parser/filevalidationworker.h
    parser/filevalidationworker.cpp
    parser/coherencecheckworker.h
    parser/coherencecheckworker.cpp
    parser/scdparser.cpp
    parser/communicationparser.cpp
    parser/cimeparser.cpp
    parser/historyeventparser.cpp
    parser/rcdparser.cpp
    parser/xlsxparser.cpp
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
    store/validationstore.cpp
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
    custom_widgets/stepbar.cpp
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
    models/simu61850filterproxy.cpp
    models/mappingmodel.cpp
    models/mappingfilterproxy.cpp
)
set(IEC104_CLIENT_FILES
    iec104/iec104client.cpp
    iec104/iec104worker.cpp
)
set(IEC61850_FILES
    iec61850/ported61850server.cpp
    iec61850/iec61850client.cpp
    iec61850/privport.cpp
)
# ====================================================================
# IEC103 模块暂未启用，先注释避免编译（需要时取消注释并恢复下面
# add_executable 中的 ${IEC103_FILES} 与 iec103 头文件目录）
# ====================================================================
# set(IEC103_FILES
#     iec103/iec103ft12.cpp
#     iec103/iec103asdu.cpp
#     iec103/iec103point.cpp
#     iec103/iec103parser.cpp
#     iec103/iec103serial.cpp
#     iec103/iec103store.cpp
#     iec103/iec103simulator.cpp
# )
set(GSE_FILES
    iec61850/gse/goosecodec.cpp
    iec61850/gse/gooseroot.cpp
    iec61850/gse/googlesocket.cpp
    iec61850/gse/goosepublisher.cpp
    iec61850/gse/googlesubscriber.cpp
    iec61850/gse/goosebuilder.cpp
    iec61850/gse/gooseengine.cpp
)
set(SIMU104_FILES
    ui/dialogs/simu104senddialog.cpp
)
set(IEC104_SERVER_FILES
    iec104/iec104server.cpp
    iec104/iec104serverworker.cpp
)
set(UI_FILES
    app/mainwindow.ui
    ui/dialogs/projectmanagerdialog.ui
    ui/dialogs/filediffdialog.ui
    ui/dialogs/applauncherdialog.ui
    ui/dialogs/iec104serverdialog.ui
    ui/dialogs/iec104clientdialog.ui
    ui/dialogs/iec61850serverdialog.ui
    ui/dialogs/iec61850clientdialog.ui
    ui/dialogs/filecontentdialog.ui
    ui/dialogs/logwindow.ui
    ui/dialogs/usermanagerdialog.ui
    ui/dialogs/projecteditdialog.ui
    ui/dialogs/projectmodedialog.ui
    ui/dialogs/mappingmanagerdialog.ui
    ui/dialogs/importscddialog.ui
    ui/dialogs/logindialog.ui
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
    ${IEC104_CLIENT_FILES}
    ${IEC104_SERVER_FILES}
    ${IEC61850_FILES}
    ${GSE_FILES}
    ${SIMU104_FILES}
    # ${IEC103_FILES}   # IEC103 模块暂未启用
    ${RESOURCE_FILES}
)

# 第三方头文件
target_include_directories(pointmatchguide
    PRIVATE
        ${PROJECT_SOURCE_DIR}
        ${PROJECT_SOURCE_DIR}/include
        ${PROJECT_SOURCE_DIR}/app
        ${PROJECT_SOURCE_DIR}/core
        ${PROJECT_SOURCE_DIR}/ui/controllers
        ${PROJECT_SOURCE_DIR}/ui/dialogs
        ${PROJECT_SOURCE_DIR}/parser
        ${PROJECT_SOURCE_DIR}/store
        ${PROJECT_SOURCE_DIR}/custom_widgets
        ${PROJECT_SOURCE_DIR}/custom_widgets/modeslideshow
        ${PROJECT_SOURCE_DIR}/models
        ${PROJECT_SOURCE_DIR}/iec104
        ${PROJECT_SOURCE_DIR}/iec61850
        # ${PROJECT_SOURCE_DIR}/iec103   # IEC103 模块暂未启用
        ${PROJECT_SOURCE_DIR}/../3rdparty/lib60870/config
        ${PROJECT_SOURCE_DIR}/../3rdparty/lib60870/src/inc/api
        ${PROJECT_SOURCE_DIR}/../3rdparty/lib60870/src/inc/internal
        ${PROJECT_SOURCE_DIR}/../3rdparty/lib60870/src/hal/inc
        ${PROJECT_SOURCE_DIR}/../3rdparty/lib60870/src/common/inc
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
        # Qt5::SerialPort   # IEC103 串口模块暂未启用
)
# 移植的 61850 内核头文件在 exe 侧也需要 MMS_LITE 宏
# （mmsdefs.h 等按宏选择 Lite 分支，缺失时引用完整版才有的 mms_defs.h）
target_compile_definitions(pointmatchguide PRIVATE MMS_LITE DEBUG_SISCO)
if(WIN32)
    # QXlsx 由 add_subdirectory 提供；网络枚举（GetAdaptersAddresses）
    # 与 UAC 提权（ShellExecuteW）需要系统库
    target_link_libraries(pointmatchguide PRIVATE
        QXlsx::QXlsx iec61850srv ws2_32 iphlpapi shell32 advapi32)
else()
    # QXlsx 与 Windows 一致，由 3rdparty/QXlsx 源码 add_subdirectory 提供
    target_link_libraries(pointmatchguide PRIVATE QXlsx::QXlsx iec61850srv)
endif()
# lib60870 静态库（其链接接口自带 ws2_32/iphlpapi/bcrypt 等系统依赖）
target_link_libraries(pointmatchguide PRIVATE lib60870)

# ====================================================================
# IEC 61850 移植内核冒烟测试（控制台程序，不依赖 GUI）
# ====================================================================
add_executable(pmg_61850_smoke
    test/iec61850smoketest.cpp
    test/simu61850modelstub.cpp
    iec61850/ported61850server.cpp
    iec61850/iec61850client.cpp
    iec61850/privport.cpp
    logging/logcategories.cpp
    pointmatchguide.qrc
)
target_compile_definitions(pmg_61850_smoke PRIVATE MMS_LITE DEBUG_SISCO)
target_include_directories(pmg_61850_smoke PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/include
    ${PROJECT_SOURCE_DIR}/parser
    ${PROJECT_SOURCE_DIR}/custom_widgets
    ${PROJECT_SOURCE_DIR}/models
    ${PROJECT_SOURCE_DIR}/iec104
    ${PROJECT_SOURCE_DIR}/iec61850
)
target_link_libraries(pmg_61850_smoke PRIVATE Qt5::Core Qt5::Network iec61850srv)
if(WIN32)
    target_link_libraries(pmg_61850_smoke PRIVATE ws2_32 winmm)
endif()

# ====================================================================
# IEC 104 客户端冒烟测试（控制台程序，不依赖 GUI）
# 覆盖 TI 表/ASDU 校验/遥控遥调确认 P/N 位/24 位 IOA 等缺陷回归
# ====================================================================
add_executable(pmg_104_smoke
    test/iec104smoketest.cpp
    iec104/iec104client.cpp
    iec104/iec104worker.cpp
    iec104/iec104server.cpp
    iec104/iec104serverworker.cpp
    core/ptmverifier.cpp
    logging/logcategories.cpp
)
target_include_directories(pmg_104_smoke PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/iec104
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}/logging
    ${PROJECT_SOURCE_DIR}/../3rdparty/lib60870/config
    ${PROJECT_SOURCE_DIR}/../3rdparty/lib60870/src/inc/api
    ${PROJECT_SOURCE_DIR}/../3rdparty/lib60870/src/inc/internal
    ${PROJECT_SOURCE_DIR}/../3rdparty/lib60870/src/hal/inc
    ${PROJECT_SOURCE_DIR}/../3rdparty/lib60870/src/common/inc
)
target_link_libraries(pmg_104_smoke PRIVATE Qt5::Core Qt5::Network lib60870)
if(WIN32)
    target_link_libraries(pmg_104_smoke PRIVATE ws2_32)
endif()

# ====================================================================
# IEC 104 真实服务端总召冒烟测试（诊断用：直连 104 服务端发总召）
# 用法：pmg_104_gi_test [ip=172.18.87.60] [port=2404] [asdu=1] [waitMs=10000]
# ====================================================================
add_executable(pmg_104_gi_test
    test/iec104gitest.cpp
    iec104/iec104client.cpp
    iec104/iec104worker.cpp
    logging/logcategories.cpp
)
target_include_directories(pmg_104_gi_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/iec104
    ${PROJECT_SOURCE_DIR}/logging
    ${PROJECT_SOURCE_DIR}/../3rdparty/lib60870/config
    ${PROJECT_SOURCE_DIR}/../3rdparty/lib60870/src/inc/api
    ${PROJECT_SOURCE_DIR}/../3rdparty/lib60870/src/inc/internal
    ${PROJECT_SOURCE_DIR}/../3rdparty/lib60870/src/hal/inc
    ${PROJECT_SOURCE_DIR}/../3rdparty/lib60870/src/common/inc
)
target_link_libraries(pmg_104_gi_test PRIVATE Qt5::Core Qt5::Network lib60870)
if(WIN32)
    target_link_libraries(pmg_104_gi_test PRIVATE ws2_32)
endif()

# ====================================================================
# IEC 103 冒烟测试（控制台程序，不依赖 GUI）
# 覆盖 FT1.2 固定/可变帧解析、校验码、粘包/半包/噪声重同步、
# ASDU 解码（测量/状态/事件/对时/报文/通用分类）、点表匹配、
# 模拟器轮询应答与保护动作自发事件。
# 说明：IEC103 模块暂未启用，本冒烟测试目标一并注释。
# ====================================================================
# add_executable(pmg_103_smoke
#     test/iec103smoketest.cpp
#     iec103/iec103ft12.cpp
#     iec103/iec103asdu.cpp
#     iec103/iec103point.cpp
#     iec103/iec103parser.cpp
#     iec103/iec103simulator.cpp
#     logging/logcategories.cpp
# )
# target_include_directories(pmg_103_smoke PRIVATE
#     ${PROJECT_SOURCE_DIR}
#     ${PROJECT_SOURCE_DIR}/iec103
#     ${PROJECT_SOURCE_DIR}/core
# )
# target_link_libraries(pmg_103_smoke PRIVATE Qt5::Core)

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
    iec104/iec104client.cpp
    iec104/iec104worker.cpp
    logging/logcategories.cpp
)
target_include_directories(pmg_iec104initializationmarker_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/iec104
    ${PROJECT_SOURCE_DIR}/logging
    ${PROJECT_SOURCE_DIR}/../3rdparty/lib60870/config
    ${PROJECT_SOURCE_DIR}/../3rdparty/lib60870/src/inc/api
    ${PROJECT_SOURCE_DIR}/../3rdparty/lib60870/src/inc/internal
    ${PROJECT_SOURCE_DIR}/../3rdparty/lib60870/src/hal/inc
    ${PROJECT_SOURCE_DIR}/../3rdparty/lib60870/src/common/inc
)
target_link_libraries(pmg_iec104initializationmarker_test PRIVATE
    Qt5::Core Qt5::Network lib60870)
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
target_link_libraries(pmg_masterstationreportbuilder_test PRIVATE Qt5::Core Qt5::Sql)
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
    ${PROJECT_SOURCE_DIR}/parser
)
target_link_libraries(pmg_corelogic_test PRIVATE Qt5::Core Qt5::Concurrent)
set_target_properties(pmg_corelogic_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME corelogic COMMAND pmg_corelogic_test)

# 监控后台 CSV 解析测试：临时文件覆盖表头、编码、时间及脏数据。
add_executable(pmg_historyeventparser_test
    test/historyeventparsertest.cpp
    parser/historyeventparser.cpp
)
target_include_directories(pmg_historyeventparser_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/parser
)
target_link_libraries(pmg_historyeventparser_test PRIVATE Qt5::Core QXlsx::QXlsx)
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
    store/masterstationpointmatchstore.cpp
    store/masterstationpointmatchstore.h
    core/dbmanager.cpp
    core/stationremotecheckengine.cpp
    core/masterstationpointmatchengine.cpp
    core/masterstationpointmatchengine.h
    core/pointmatchtransport.h
    core/reportbuilder.cpp
    core/masterstationreportbuilder.cpp
    core/reportbuilder.h
    core/reportpdfwriter.cpp
    core/reportpdfwriter.h
    parser/xlsxparser.cpp
    parser/xlsxparser.h
    ui/controllers/pointmatchtransportadapter.cpp
    ui/controllers/pointmatchtransportadapter.h
    ui/controllers/stationremotecheckcontroller.cpp
    ui/controllers/masterstationpointmatchcontroller.cpp
    ui/controllers/masterstationpointmatchcontroller.h
    ui/controllers/reportpagecontroller.cpp
    ui/controllers/reportpagecontroller.h
    ui/controllers/networkconfigcontroller.cpp
    ui/controllers/simu104controller.cpp
    ui/controllers/simu104controller.h
    ui/controllers/simu61850controller.cpp
    ui/controllers/simu61850controller.h
    iec61850/ported61850server.cpp
    iec61850/ported61850server.h
    models/columnfilterproxymodel.cpp
    custom_widgets/filterheaderview.cpp
    models/simu104model.cpp
    models/simu104model.h
    models/simu104filterproxy.cpp
    models/simu104filterproxy.h
    models/simu61850model.cpp
    models/simu61850model.h
    models/simu61850filterproxy.cpp
    models/simu61850filterproxy.h
    app/mainwindow.ui
)
target_include_directories(pmg_pointmatch_layer_compile_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}/app
    ${PROJECT_SOURCE_DIR}/ui/controllers
    ${PROJECT_SOURCE_DIR}/models
    ${PROJECT_SOURCE_DIR}/parser
    ${PROJECT_SOURCE_DIR}/ui
    ${PROJECT_SOURCE_DIR}/ui/dialogs
    ${PROJECT_SOURCE_DIR}/custom_widgets
    ${PROJECT_SOURCE_DIR}/../3rdparty/61850/inc
    ${PROJECT_SOURCE_DIR}/../3rdparty/lib60870/config
    ${PROJECT_SOURCE_DIR}/../3rdparty/lib60870/src/inc/api
    ${PROJECT_SOURCE_DIR}/../3rdparty/lib60870/src/inc/internal
    ${PROJECT_SOURCE_DIR}/../3rdparty/lib60870/src/hal/inc
    ${PROJECT_SOURCE_DIR}/../3rdparty/lib60870/src/common/inc
)
target_link_libraries(pmg_pointmatch_layer_compile_test PRIVATE
    Qt5::Core Qt5::Widgets Qt5::Sql Qt5::Network QXlsx::QXlsx iec61850srv lib60870)
target_compile_definitions(pmg_pointmatch_layer_compile_test PRIVATE MMS_LITE DEBUG_SISCO)

# RCD 解析回归：覆盖遥控、遥调、空区段及未知区段。
add_executable(pmg_rcdparser_test
    test/rcdparsertest.cpp
    parser/rcdparser.cpp
)
target_include_directories(pmg_rcdparser_test PRIVATE
    ${PROJECT_SOURCE_DIR}/parser
)
target_link_libraries(pmg_rcdparser_test PRIVATE Qt5::Core)
set_target_properties(pmg_rcdparser_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME rcdparser COMMAND pmg_rcdparser_test)

# SCD 校验器规则级测试：直接构造解析结果，避免与 XML 解析职责耦合。
add_executable(pmg_scdvalidator_test
    test/scdvalidatortest.cpp
    validate/scdvalidator.cpp
)
target_include_directories(pmg_scdvalidator_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/parser
    ${PROJECT_SOURCE_DIR}/models
    ${PROJECT_SOURCE_DIR}/validate
)
target_link_libraries(pmg_scdvalidator_test PRIVATE Qt5::Core Qt5::Xml)
set_target_properties(pmg_scdvalidator_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME scdvalidator COMMAND pmg_scdvalidator_test)

# Store 层集成测试：临时 SQLite 库覆盖配置、工程文件和校验记录流程。
add_executable(pmg_storeintegration_test
    test/storeintegrationtest.cpp
    store/configstore.cpp
    store/projectstore.cpp
    store/validationstore.cpp
)
target_include_directories(pmg_storeintegration_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}/store
)
target_link_libraries(pmg_storeintegration_test PRIVATE Qt5::Core Qt5::Sql)
set_target_properties(pmg_storeintegration_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME storeintegration COMMAND pmg_storeintegration_test)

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
    parser/scdparser.cpp
    parser/communicationparser.cpp
    custom_widgets/modeslideshow/modecard.cpp
    custom_widgets/modeslideshow/modeslideshow.cpp
    pointmatchguide.qrc
)
target_include_directories(pmg_uibusiness_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
    ${PROJECT_SOURCE_DIR}/models
    ${PROJECT_SOURCE_DIR}/parser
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
)
add_test(NAME uibusiness COMMAND pmg_uibusiness_test)

# IEC 61850 客户端界面回归：覆盖跨域旧变量隔离、列表失败的数据保留、
# SCD 描述/IED 映射注入、报告值回填与类型/关键字过滤。
add_executable(pmg_iec61850clientdialog_test
    test/iec61850clientdialogtest.cpp
    ui/dialogs/iec61850clientdialog.cpp
    ui/dialogs/iec61850clientdialog.ui
    iec61850/iec61850client.cpp
    parser/scdparser.cpp
    parser/communicationparser.cpp
)
target_include_directories(pmg_iec61850clientdialog_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/ui
    ${PROJECT_SOURCE_DIR}/ui/dialogs
    ${PROJECT_SOURCE_DIR}/iec61850
    ${PROJECT_SOURCE_DIR}/parser
    ${PROJECT_SOURCE_DIR}/models
)
target_link_libraries(pmg_iec61850clientdialog_test PRIVATE
    Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Network Qt5::Xml Qt5::Test)
add_test(NAME iec61850clientdialog COMMAND pmg_iec61850clientdialog_test)

# IEC 61850 InformationReport 解码单元测试：
# 以真实服务端抓包帧为基准，覆盖 BRCB 数据集报告/简单报告/异常输入。
add_executable(pmg_iec61850reportdecoder_test
    test/iec61850reportdecodertest.cpp
    iec61850/iec61850client.cpp
)
target_include_directories(pmg_iec61850reportdecoder_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/iec61850
)
target_link_libraries(pmg_iec61850reportdecoder_test PRIVATE
    Qt5::Core Qt5::Network Qt5::Test)
add_test(NAME iec61850reportdecoder COMMAND pmg_iec61850reportdecoder_test)

# IEC 61850 服务端模拟界面纯逻辑测试：点表过滤谓词与自动模拟取值算法
# （header-only helper，不依赖 61850 协议栈与 Widgets）
add_executable(pmg_iec61850simuhelper_test
    test/iec61850simuhelpertest.cpp
)
target_include_directories(pmg_iec61850simuhelper_test PRIVATE
    ${PROJECT_SOURCE_DIR}/ui/dialogs
)
target_link_libraries(pmg_iec61850simuhelper_test PRIVATE
    Qt5::Core Qt5::Test)
add_test(NAME iec61850simuhelper COMMAND pmg_iec61850simuhelper_test)

# 映射重建单元测试（评审项5 跨 worker 公共流程重构的回归）
# 用临时 SQLite 文件库执行 RCD→SCD 与 主站→RCD 重建并校验结果；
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

# 既有冒烟测试接入 CTest
add_test(NAME iec104_smoke COMMAND pmg_104_smoke)
# 61850 冒烟测试后续阶段会读取 ST/MX 模型，CTest 必须显式传入最小 SCD；
# 空参数只会启动空服务，无法完成模型读写与报告验证。
add_test(NAME iec61850_smoke COMMAND pmg_61850_smoke
    "${PROJECT_SOURCE_DIR}/../testfile/yj_little.scd" 1102)
# add_test(NAME iec103_smoke COMMAND pmg_103_smoke)   # IEC103 模块暂未启用

# SCD 版本/谱系解析单元测试（Edition 判定 / 厂商混合标记 / 校验 Warning）
add_executable(pmg_scdversion_test
    test/scdversiontest.cpp
    parser/scdparser.cpp
    parser/communicationparser.cpp
)
target_include_directories(pmg_scdversion_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/parser
    ${PROJECT_SOURCE_DIR}/models
)
target_link_libraries(pmg_scdversion_test PRIVATE Qt5::Core Qt5::Xml)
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

# 为本地与 CI 运行提供稳定的分类和失败上限。协议冒烟涉及异步服务启动，
# 超时单独放宽；纯逻辑测试应在较短时间内完成。
set_tests_properties(
    pointtype projectmode corelogic historyeventparser scdvalidator storeintegration
    mappingrebuild scdversion iec61850clientdialog masterstationrowfilter
    modeslideshow columnfilter
    PROPERTIES TIMEOUT 30 LABELS "unit"
)
set_tests_properties(iec104_smoke PROPERTIES TIMEOUT 60 LABELS "smoke;protocol")
set_tests_properties(iec61850_smoke PROPERTIES TIMEOUT 240 LABELS "smoke;protocol")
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
if(WIN32)
    # 当前 Qt 5 Windows 部署仅包含 qwindows 平台插件，offscreen 会卡在初始化。
    set_tests_properties(iec61850clientdialog PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=windows;QT_QPA_PLATFORM_PLUGIN_PATH=${DEP_ROOT}/bin/platforms"
    )
else()
    set_tests_properties(iec61850clientdialog PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
endif()

# 构建树直接运行数据库测试时，QSQLITE 尚未由 windeployqt 复制到输出目录。
# 从 Qt5_DIR 推导原始插件目录，保证测试不依赖打包步骤。
get_filename_component(_qt5_root "${Qt5_DIR}/../../.." ABSOLUTE)
set(_qt5_plugin_dir "${_qt5_root}/plugins")
if(EXISTS "${_qt5_plugin_dir}")
    set_tests_properties(mappingrebuild storeintegration PROPERTIES
        ENVIRONMENT "QT_PLUGIN_PATH=${_qt5_plugin_dir}"
    )
endif()


