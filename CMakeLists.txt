cmake_minimum_required(VERSION 3.14)

project(PointMatchGuide
    VERSION 0.1
    LANGUAGES CXX
)

# =========================
# 可执行文件输出目录
# - 目标目录：<源码目录>/../dep/bin
# - 兼容单配置与多配置生成器（Debug/Release 等）
# =========================
get_filename_component(POINTMATCHGUIDE_BIN_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/../../dep/bin"
    ABSOLUTE
)
file(MAKE_DIRECTORY "${POINTMATCHGUIDE_BIN_DIR}")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${POINTMATCHGUIDE_BIN_DIR}")
foreach(cfg DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${cfg} "${POINTMATCHGUIDE_BIN_DIR}")
endforeach()

# =========================
# Qt 自动工具
# =========================
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

# =========================
# C++ 标准
# =========================
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# 让 moc/uic 能找到当前目录头文件
set(CMAKE_INCLUDE_CURRENT_DIR ON)

# =========================
# 查找 Qt5 模块
# =========================
find_package(Qt5 REQUIRED COMPONENTS
    Widgets
    Xml
    Network
    WebSockets
)

# =========================
# 源文件
# =========================
set(PROJECT_SOURCES
    main.cpp
    mainwindow.cpp
    mainwindow.h
    mainwindow.ui
    pointmatchguide.qrc

    custom_widgets/stepbar.h
    custom_widgets/stepbar.cpp

    parser/scdparser.h
    parser/scdparser.cpp
    parser/cimeparser.h
    parser/cimeparser.cpp
    parser/rcdparser.h
    parser/rcdparser.cpp
    parser/xlsxparser.h
    parser/xlsxparser.cpp

    page_61850.h
    page_61850.cpp
    page_61850.ui
    page_importscd.h
    page_importscd.cpp
    parser/scdworker.h
)

# =========================
# 可执行文件
# =========================
add_executable(pointmatchguide
    ${PROJECT_SOURCES}
)

set_target_properties(pointmatchguide PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${POINTMATCHGUIDE_BIN_DIR}"
)

# =========================
# 第三方头文件
# =========================
target_include_directories(pointmatchguide
    PRIVATE
        ./include
        ./parser
        /usr/wiscom/tools/naritool/inc
        /usr/wiscom/vobs/common/3rdparty/QXlsx/header
)

# =========================
# 链接库
# =========================
target_link_libraries(pointmatchguide
    PRIVATE
        /usr/wiscom/tools/naritool/dep/bin/libmms_bridgeapi.so
        /home/epacs/epacs5000/sys/libQXlsx.so

        Qt5::Widgets
        Qt5::Xml
        Qt5::Network
        Qt5::WebSockets
        # QXlsx::QXlsx
)

# =========================
# 平台属性（保留，不影响 Linux）
# =========================
set_target_properties(pointmatchguide PROPERTIES
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
)
