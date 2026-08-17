cmake_minimum_required(VERSION 3.14)

# ====================================================================
# Android IEC 104 App（Qt Quick/QML）
# 完全独立于桌面主程序，仅复用 src/iec104 协议层 + lib60870-C
# ====================================================================
if(NOT ANDROID)
    return()
endif()

find_package(Qt5 REQUIRED COMPONENTS Quick Qml)

set(MOBILE_SRC
    main.cpp
    qmlclient.h
    qmlclient.cpp
)

set(MOBILE_QRC
    qml/qml.qrc
)

# 协议层源文件（直接引用，不走库；保持与桌面端同步更新）
set(IEC104_SRC
    ${CMAKE_CURRENT_SOURCE_DIR}/../../iec104/iec104client.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../iec104/iec104worker.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../iec104/iec104server.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/../../iec104/iec104serverworker.cpp
)

set(LOG_SRC
    ${CMAKE_CURRENT_SOURCE_DIR}/../../logging/logcategories.cpp
)

# 产物输出与主程序一致：exe → DEP_ROOT/bin
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${DEP_ROOT}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${DEP_ROOT}/bin)

add_executable(pointmatchguide_mobile
    ${MOBILE_SRC}
    ${MOBILE_QRC}
    ${IEC104_SRC}
    ${LOG_SRC}
)

target_include_directories(pointmatchguide_mobile PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../../iec104
    ${CMAKE_CURRENT_SOURCE_DIR}/../../core
    ${CMAKE_CURRENT_SOURCE_DIR}/../../logging
    ${CMAKE_CURRENT_SOURCE_DIR}/../../../3rdparty/lib60870/config
    ${CMAKE_CURRENT_SOURCE_DIR}/../../../3rdparty/lib60870/src/inc/api
    ${CMAKE_CURRENT_SOURCE_DIR}/../../../3rdparty/lib60870/src/inc/internal
    ${CMAKE_CURRENT_SOURCE_DIR}/../../../3rdparty/lib60870/src/hal/inc
    ${CMAKE_CURRENT_SOURCE_DIR}/../../../3rdparty/lib60870/src/common/inc
)

target_link_libraries(pointmatchguide_mobile PRIVATE
    Qt5::Core Qt5::Network Qt5::Quick Qt5::Qml
    lib60870
)

if(ANDROID)
    set_target_properties(pointmatchguide_mobile PROPERTIES
        QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../../android"
    )
endif()
