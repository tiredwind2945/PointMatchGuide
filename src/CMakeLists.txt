cmake_minimum_required(VERSION 3.14)
project(PointMatchGuide
    VERSION 0.1
    LANGUAGES CXX
)

# 启用 CTest：使下方各 add_test 可通过 ctest 一键运行（.主程序不受影响）
enable_testing()

# 设置目标生成位置（可用 -DDEP_ROOT=... 覆盖；默认在仓库上级的 dep 目录）
set(DEP_ROOT "${PROJECT_SOURCE_DIR}/../../../dep" CACHE PATH "依赖与产物输出根目录")
# 可执行/DLL 与静态库均按构建类型分流，避免 Debug/Release 在同一目录互相覆盖。
# Release 保持输出到 ${DEP_ROOT}/bin（现有运行路径不变），Debug 独立到 bin/debug。
# （Ninja 单配置：CMAKE_BUILD_TYPE 在配置期已确定）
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
add_subdirectory(${PROJECT_SOURCE_DIR}/../3rdparty/mmslite   ${CMAKE_BINARY_DIR}/mmslite)
add_subdirectory(${PROJECT_SOURCE_DIR}/../3rdparty/mmssrv    ${CMAKE_BINARY_DIR}/mmssrv)
add_subdirectory(${PROJECT_SOURCE_DIR}/../3rdparty/p61850srv ${CMAKE_BINARY_DIR}/p61850srv)

# 源代码文件（按目录分层：app=入口/主窗，core=业务服务，ui/controllers=页面控制器，ui/dialogs=对话框）
set(SRC_FILES
    app/main.cpp
    app/mainwindow.cpp
    app/page_importscd.cpp
    ui/controllers/importcontroller.cpp
    ui/controllers/validationcontroller.cpp
    ui/controllers/networkconfigcontroller.cpp
    ui/controllers/channelconfigcontroller.cpp
    ui/controllers/simu104controller.cpp
    ui/controllers/simu61850controller.cpp
    ui/controllers/pointmatchcontroller.cpp
    ui/controllers/backendverifycontroller.cpp
    ui/controllers/reportpagecontroller.cpp
    core/powerdictmanager.cpp
    core/powerpointenginepro.cpp
    core/dbmanager.cpp
    core/projectmanager.cpp
    core/ptm_verifier.cpp
    core/pointmatchengine.cpp
    core/backendverifier.cpp
    core/reportbuilder.cpp
    core/reportpdfwriter.cpp
    core/refmatcher.cpp
    ui/dialogs/logindialog.cpp
    ui/dialogs/usermanagerdialog.cpp
    ui/dialogs/projectmanagerdialog.cpp
    ui/dialogs/projecteditdialog.cpp
    ui/dialogs/mappingmanagerdialog.cpp
    ui/dialogs/protocol61850dialog.cpp
    ui/dialogs/pointmatchconfigdialog.cpp
    ui/dialogs/filecontentdialog.cpp
    ui/dialogs/filediffdialog.cpp
    logging/logcategories.cpp
    logging/logmanager.cpp
    logging/logwindow.cpp
)
set(PARSER_FILES
    parser/scdworker.h
    parser/excelimportworker.h
    parser/excelimportworker.cpp
    parser/asyncutil.h
    parser/rcdimportworker.h
    parser/rcdimportworker.cpp
    parser/scdwriteworker.h
    parser/scdwriteworker.cpp
    parser/filevalidationworker.h
    parser/filevalidationworker.cpp
    parser/coherencecheckworker.h
    parser/coherencecheckworker.cpp
    parser/scdparser.cpp
    parser/CommunicationParser.cpp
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
    validate/scd_validator.cpp
    validate/rcd_validator.cpp
    validate/mapping_validator.cpp
    validate/pointtable_validator.cpp
    validate/cime_validator.cpp
    validate/validator_manager.cpp
)
set(CUSTOM_WIDGET_FILES
    custom_widgets/stepbar.cpp
)
set(MODEL_FILES
    models/simu104_model.cpp
    models/simu104_filter_proxy.cpp
    models/simu61850_model.cpp
    models/simu61850_filter_proxy.cpp
    models/mapping_model.cpp
    models/mapping_filter_proxy.cpp
)
set(IEC104_CLIENT_FILES
    iec104/iec104client.cpp
)
set(IEC61850_FILES
    iec61850/ported61850server.cpp
    iec61850/privport.cpp
)
set(GSE_FILES
    iec61850/gse/goose_codec.cpp
    iec61850/gse/goose_root.cpp
    iec61850/gse/goose_socket.cpp
    iec61850/gse/goose_publisher.cpp
    iec61850/gse/goose_subscriber.cpp
    iec61850/gse/goose_builder.cpp
    iec61850/gse/goose_engine.cpp
)
set(SIMU104_FILES
    ui/dialogs/simu104_send_dialog.cpp
)
set(UI_FILES
    app/mainwindow.ui
    ui/dialogs/projectmanagerdialog.ui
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
    ${IEC61850_FILES}
    ${GSE_FILES}
    ${SIMU104_FILES}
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
        ${PROJECT_SOURCE_DIR}/models
        ${PROJECT_SOURCE_DIR}/iec104
        ${PROJECT_SOURCE_DIR}/iec61850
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

# ====================================================================
# Qt 运行库部署（仅主程序）
# 构建完成后用 Qt 自带 windeployqt 把依赖的 Qt DLL / 平台插件 / SQL
# 驱动 / MSVC 运行库复制到 exe 旁（如 d:\dep\bin\Release），
# 否则未安装 Qt 的机器上启动会报缺少 Qt5Core.dll 等。
# 按当前构建配置自动选择 --debug / --release。
# ====================================================================
if(WIN32)
    # 由 Qt5::Core 的导入库路径推导 Qt 安装目录的 bin（避免硬编码 Qt 路径）
    get_target_property(_qt5core_release Qt5::Core IMPORTED_LOCATION_RELEASE)
    if(_qt5core_release)
        set(_qt5core_dll "${_qt5core_release}")
    else()
        get_target_property(_qt5core_dll Qt5::Core IMPORTED_LOCATION)
    endif()
    if(_qt5core_dll)
        get_filename_component(_qt_bin_dir "${_qt5core_dll}" DIRECTORY)
        set(_windeployqt "${_qt_bin_dir}/windeployqt.exe")
        if(EXISTS "${_windeployqt}")
            add_custom_command(TARGET pointmatchguide POST_BUILD
                COMMAND "${_windeployqt}"
                    --no-translations
                    "$<IF:$<CONFIG:Debug>,--debug,--release>"
                    "$<TARGET_FILE:pointmatchguide>"
                COMMENT "windeployqt 部署 Qt 运行库到 exe 旁"
                VERBATIM
            )
        else()
            message(WARNING "未找到 windeployqt（${_windeployqt}），跳过 Qt 运行库部署")
        endif()
    endif()
endif()

# ====================================================================
# IEC 61850 移植内核冒烟测试（控制台程序，不依赖 GUI）
# ====================================================================
add_executable(pmg_61850_smoke
    test/61850_smoke_test.cpp
    test/simu61850_model_stub.cpp
    iec61850/ported61850server.cpp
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
    test/iec104_smoke_test.cpp
    iec104/iec104client.cpp
    logging/logcategories.cpp
)
target_include_directories(pmg_104_smoke PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/iec104
    ${PROJECT_SOURCE_DIR}/logging
)
target_link_libraries(pmg_104_smoke PRIVATE Qt5::Core Qt5::Network)

# ====================================================================
# 单元测试（控制台程序，接入 CTest；各 add_test 由 enable_testing 启用）
# ====================================================================

# NTP/SNTP 协议层单元测试（无 GUI、无网络；纯协议编解码）
# 此前孤儿目标未接入构建，此处补齐接线。
add_executable(pmg_ntp_test
    test/ntp_protocol_test.cpp
    timesync/ntp_protocol.cpp
)
target_include_directories(pmg_ntp_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_ntp_test PRIVATE Qt5::Core)
add_test(NAME ntp_protocol COMMAND pmg_ntp_test)

# 点类型常量/辅助函数单元测试（评审项4 点类型魔法值抽取的回归）
add_executable(pmg_pointtype_test
    test/pointtype_test.cpp
)
target_include_directories(pmg_pointtype_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/core
)
target_link_libraries(pmg_pointtype_test PRIVATE Qt5::Core)
add_test(NAME pointtype COMMAND pmg_pointtype_test)

# 映射重建单元测试（评审项5 跨 worker 公共流程重构的回归）
# 用临时 SQLite 文件库执行 RCD→SCD 与 主站→RCD 重建并校验结果；
# 遥控/遥调名称相似度匹配（Control）依赖词典资源且属启发式，不在确定性单测覆盖。
# 注意：运行本测试需要 QSQLITE 驱动插件可加载（ctest 前先 windeployqt 部署）。
add_executable(pmg_mappingrebuild_test
    test/mappingrebuild_test.cpp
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
add_test(NAME iec61850_smoke COMMAND pmg_61850_smoke)

# 配置完成后自动将 compile_commands.json 同步到源码目录（供 clangd 使用）
if(WIN32)
    # Windows 不支持 create_symlink（需要管理员/开发者模式），且该文件要到
    # generate 阶段才生成，因此在构建完成后复制（VS 生成器不产出则跳过）
    add_custom_command(TARGET pointmatchguide POST_BUILD
        COMMAND ${CMAKE_COMMAND}
            -DSRC_CC=${CMAKE_BINARY_DIR}/compile_commands.json
            -DDST_CC=${CMAKE_SOURCE_DIR}/compile_commands.json
            -P ${CMAKE_SOURCE_DIR}/cmake/sync_compile_commands.cmake
        COMMENT "同步 compile_commands.json 到源码目录"
    )
else()
    execute_process(
        COMMAND ${CMAKE_COMMAND} -E create_symlink
            "${CMAKE_BINARY_DIR}/compile_commands.json"
            "${CMAKE_SOURCE_DIR}/compile_commands.json"
    )
endif()
