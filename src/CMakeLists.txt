cmake_minimum_required(VERSION 3.14)
project(PointMatchGuide
    VERSION 0.1
    LANGUAGES CXX
)

# 设置目标生成位置（可用 -DDEP_ROOT=... 覆盖；默认在仓库上级的 dep 目录）
set(DEP_ROOT "${PROJECT_SOURCE_DIR}/../../../dep" CACHE PATH "依赖与产物输出根目录")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${DEP_ROOT}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${DEP_ROOT}/bin)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${DEP_ROOT}/lib)
# 设置C++标准
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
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
#   Windows：直接编译源码（开发机无预编译库，源码在仓库上级 vobs 目录）
#   Linux：  使用部署机预编译库（/home/epacs/...）
# ====================================================================
set(QXLSX_SOURCE_DIR "" CACHE PATH "QXlsx 源码根目录（Windows 编译用）")
if(WIN32)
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
else()
    set(QXlsx_INCLUDE_DIR "" CACHE PATH "QXlsx 头文件目录（Linux）")
    set(QXlsx_LIBRARY "" CACHE FILEPATH "QXlsx 库文件路径（Linux）")
    if(NOT QXlsx_INCLUDE_DIR)
        set(QXlsx_INCLUDE_DIR "/usr/wiscom/vobs/common/3rdparty/QXlsx/header")
    endif()
    if(NOT QXlsx_LIBRARY)
        set(QXlsx_LIBRARY "/home/epacs/epacs5000/sys/libQXlsx.so")
    endif()
    if(NOT EXISTS "${QXlsx_INCLUDE_DIR}/xlsxdocument.h" OR NOT EXISTS "${QXlsx_LIBRARY}")
        message(FATAL_ERROR
            "未找到 QXlsx 头文件/库。\n"
            "请通过 -DQXlsx_INCLUDE_DIR=... / -DQXlsx_LIBRARY=... 指定。")
    endif()
endif()

# 源代码文件
set(SRC_FILES
    main.cpp
    mainwindow.cpp
    importcontroller.cpp
    validationcontroller.cpp
    networkconfigcontroller.cpp
    channelconfigcontroller.cpp
    simu104controller.cpp
    simu61850controller.cpp
    page_importscd.cpp
    powerdictmanager.cpp
    powerpointenginepro.cpp
    dbmanager.cpp
    configstore.cpp
    projectstore.cpp
    channelconfigstore.cpp
    iedstore.cpp
    pointtablestore.cpp
    mappingstore.cpp
    logindialog.cpp
    usermanagerdialog.cpp
    projectmanagerdialog.cpp
    projecteditdialog.cpp
    projectmanager.cpp
    mappingmanagerdialog.cpp
    protocol61850dialog.cpp
    pointmatchconfigdialog.cpp
    pointmatchconfigstore.cpp
    ptm_verifier.cpp
    pointmatchengine.cpp
    pointmatchcontroller.cpp
    backendverifier.cpp
    backendverifycontroller.cpp
    reportbuilder.cpp
    reportpagecontroller.cpp
    reportpdfwriter.cpp
    refmatcher.cpp
    validationstore.cpp
    logging/logcategories.cpp
    logging/logmanager.cpp
    logging/logwindow.cpp
    filecontentdialog.cpp
    filediffdialog.cpp
)
set(PARSER_FILES
    parser/scdworker.h
    parser/scdparser.cpp
    parser/CommunicationParser.cpp
    parser/cimeparser.cpp
    parser/historyeventparser.cpp
    parser/rcdparser.cpp
    parser/xlsxparser.cpp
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
)
set(IEC104_CLIENT_FILES
    iec104/iec104client.cpp
)
set(IEC61850_FILES
    iec61850/iec61850server.cpp
)
set(SIMU104_FILES
    simu104_send_dialog.cpp
)
set(UI_FILES
    mainwindow.ui
    projectmanagerdialog.ui
)
set(RESOURCE_FILES
    pointmatchguide.qrc
)

add_executable(pointmatchguide
    WIN32
    ${SRC_FILES}
    ${UI_FILES}
    ${PARSER_FILES}
    ${VALIDATE_FILES}
    ${CUSTOM_WIDGET_FILES}
    ${MODEL_FILES}
    ${IEC104_CLIENT_FILES}
    ${IEC61850_FILES}
    ${SIMU104_FILES}
    ${RESOURCE_FILES}
)

# 第三方头文件
target_include_directories(pointmatchguide
    PRIVATE
        ${PROJECT_SOURCE_DIR}/include
        ${PROJECT_SOURCE_DIR}/parser
        ${PROJECT_SOURCE_DIR}/custom_widgets
        ${PROJECT_SOURCE_DIR}/models
        ${PROJECT_SOURCE_DIR}/iec104
        ${PROJECT_SOURCE_DIR}/iec61850
        ${PROJECT_SOURCE_DIR}/delegate
)
if(NOT WIN32)
    target_include_directories(pointmatchguide PRIVATE ${QXlsx_INCLUDE_DIR})
endif()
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
if(WIN32)
    # Windows：QXlsx 由 add_subdirectory 提供；网络枚举（GetAdaptersAddresses）
    # 与 UAC 提权（ShellExecuteW）需要系统库
    target_link_libraries(pointmatchguide PRIVATE QXlsx::QXlsx ws2_32 iphlpapi shell32 advapi32)
else()
    target_link_libraries(pointmatchguide PRIVATE ${QXlsx_LIBRARY})
endif()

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
