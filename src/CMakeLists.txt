cmake_minimum_required(VERSION 3.14)
project(PointMatchGuide
    VERSION 0.1
    LANGUAGES CXX
)

# 设置目标生成位置
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${PROJECT_SOURCE_DIR}/../../../dep/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${PROJECT_SOURCE_DIR}/../../../dep/bin)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${PROJECT_SOURCE_DIR}/../../../dep/lib)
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

# 查找 Qt5 模块
set(Qt5_DIR "/usr/wiscom/tools/Qt5.15.2/5.15.2/gcc_64/lib/cmake/Qt5")
find_package(Qt5 REQUIRED COMPONENTS
    Widgets
    Xml
    Network
    WebSockets
    Concurrent
    Sql
    Svg
)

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
        ${PROJECT_SOURCE_DIR}/../../../inc
        /usr/wiscom/vobs/common/3rdparty/QXlsx/header
)

# 链接库
target_link_libraries(pointmatchguide
    PRIVATE
        /home/epacs/epacs5000/sys/libQXlsx.so

        Qt5::Widgets
        Qt5::Xml
        Qt5::Network
        Qt5::WebSockets
        Qt5::Concurrent
        Qt5::Sql
        Qt5::Svg
        # QXlsx::QXlsx
)

# 配置完成后自动将 compile_commands.json 链接到源码目录（供 clangd 使用）
execute_process(
    COMMAND ${CMAKE_COMMAND} -E create_symlink
        "${CMAKE_BINARY_DIR}/compile_commands.json"
        "${CMAKE_SOURCE_DIR}/compile_commands.json"
)
