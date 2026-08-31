cmake_minimum_required(VERSION 3.16)
# 独立 UI 集成测试：使用真实 Controller/Store，不构建或启动主程序及协议服务。
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(SequenceForwardingSelectionTest LANGUAGES CXX)
    enable_testing()
    find_package(Qt5 5.15 REQUIRED COMPONENTS Widgets Sql Test)
endif()
get_filename_component(PMG_SELECTION_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
# 可指向隔离的旧版 Controller 目录，用同一测试/工程副本做修复前后对照。
set(PMG_SELECTION_CONTROLLER_ROOT "${PMG_SELECTION_SOURCE}" CACHE PATH "Controller source root for comparison")
add_executable(pmg_sequenceforwardingselection_test
    ../sequenceforwardingselectiontest.cpp
    ${PMG_SELECTION_CONTROLLER_ROOT}/ui/controllers/sequenceforwardingcontroller.cpp
    ${PMG_SELECTION_CONTROLLER_ROOT}/ui/controllers/sequenceforwardingcontroller.h
    ${PMG_SELECTION_SOURCE}/ui/controllers/sequenceforwardingtable.cpp
    ${PMG_SELECTION_SOURCE}/custom_widgets/filterheaderview.cpp
    ${PMG_SELECTION_SOURCE}/custom_widgets/filterheaderview.h
    ${PMG_SELECTION_SOURCE}/core/sequenceforwardingengine.cpp
    ${PMG_SELECTION_SOURCE}/core/sequenceforwardingengine.h
    ${PMG_SELECTION_SOURCE}/core/pointmatchtransport.h
    ${PMG_SELECTION_SOURCE}/core/dbmanager.cpp
    ${PMG_SELECTION_SOURCE}/core/refmatcher.cpp
    ${PMG_SELECTION_SOURCE}/core/sequenceforwarding.cpp
    ${PMG_SELECTION_SOURCE}/store/configstore.cpp
    ${PMG_SELECTION_SOURCE}/store/projectstore.cpp
    ${PMG_SELECTION_SOURCE}/store/channelconfigstore.cpp
    ${PMG_SELECTION_SOURCE}/store/iedstore.cpp
    ${PMG_SELECTION_SOURCE}/store/pointtablestore.cpp
    ${PMG_SELECTION_SOURCE}/store/mappingstore.cpp
    ${PMG_SELECTION_SOURCE}/store/pointmatchconfigstore.cpp
    ${PMG_SELECTION_SOURCE}/store/masterstationpointmatchstore.cpp
    ${PMG_SELECTION_SOURCE}/store/backendverificationstore.cpp
    ${PMG_SELECTION_SOURCE}/store/sequenceforwardingstore.cpp)
target_include_directories(pmg_sequenceforwardingselection_test PRIVATE
    ${PMG_SELECTION_CONTROLLER_ROOT} ${PMG_SELECTION_SOURCE} ${PMG_SELECTION_SOURCE}/core
    ${PMG_SELECTION_SOURCE}/ui/controllers)
target_link_libraries(pmg_sequenceforwardingselection_test PRIVATE Qt5::Widgets Qt5::Sql Qt5::Test)
target_compile_features(pmg_sequenceforwardingselection_test PRIVATE cxx_std_17)
if(MSVC)
    target_compile_options(pmg_sequenceforwardingselection_test PRIVATE /utf-8)
endif()
set_target_properties(pmg_sequenceforwardingselection_test PROPERTIES
    AUTOMOC ON AUTOUIC ON AUTORCC OFF
    AUTOUIC_SEARCH_PATHS "${PMG_SELECTION_SOURCE}/app")
add_test(NAME sequenceforwardingselection COMMAND pmg_sequenceforwardingselection_test)
set_tests_properties(sequenceforwardingselection PROPERTIES
    TIMEOUT 90 LABELS "ui;integration;sequenceforwarding")
if(NOT WIN32)
    set_tests_properties(sequenceforwardingselection PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
