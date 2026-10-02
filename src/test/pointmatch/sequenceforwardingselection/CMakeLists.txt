cmake_minimum_required(VERSION 3.16)
# 独立 UI 集成测试：使用真实 Controller/Store，不构建或启动主程序及协议服务。
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(SequenceForwardingSelectionTest LANGUAGES CXX)
    enable_testing()
    find_package(Qt5 5.15 REQUIRED COMPONENTS Widgets Sql Test Xml)
endif()
get_filename_component(PMG_SELECTION_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
# 可指向隔离的旧版 Controller 目录，用同一测试/工程副本做修复前后对照。
set(PMG_SELECTION_CONTROLLER_ROOT "${PMG_SELECTION_SOURCE}" CACHE PATH "Controller source root for comparison")
add_executable(pmg_sequenceforwardingselection_test
    sequenceforwardingselectiontest.cpp
    ${PMG_SELECTION_SOURCE}/projectdata/import/rcdimportworker.cpp
    ${PMG_SELECTION_SOURCE}/projectdata/import/rcdimportworker.h
    ${PMG_SELECTION_SOURCE}/projectdata/import/rcdpointtablepreview.cpp
    ${PMG_SELECTION_SOURCE}/projectdata/import/rcdpointtablepreview.h
    ${PMG_SELECTION_SOURCE}/projectdata/mapping/mappingrebuild.cpp
    ${PMG_SELECTION_CONTROLLER_ROOT}/pointmatch/sequenceforwarding/ui/sequenceforwardingcontroller.cpp
    ${PMG_SELECTION_CONTROLLER_ROOT}/pointmatch/sequenceforwarding/ui/sequenceforwardingmanualsession.cpp
    ${PMG_SELECTION_CONTROLLER_ROOT}/pointmatch/sequenceforwarding/ui/sequenceforwardingcontroller.h
    ${PMG_SELECTION_SOURCE}/pointmatch/sequenceforwarding/ui/sequenceforwardingtable.cpp
    ${PMG_SELECTION_SOURCE}/ui/widgets/filterheaderview.cpp
    ${PMG_SELECTION_SOURCE}/ui/widgets/filterheaderview.h
    ${PMG_SELECTION_SOURCE}/pointmatch/sequenceforwarding/core/sequenceforwardingengine.cpp
    ${PMG_SELECTION_SOURCE}/pointmatch/sequenceforwarding/core/sequenceforwardingengine.h
    ${PMG_SELECTION_SOURCE}/pointmatch/common/core/pointmatchtransport.h
    ${PMG_SELECTION_SOURCE}/pointmatch/common/ui/pointmatchstatus.cpp
    ${PMG_SELECTION_SOURCE}/pointmatch/common/ui/pointmatchstatus.h
    ${PMG_SELECTION_SOURCE}/store/facade/dbmanager.cpp
    ${PMG_SELECTION_SOURCE}/pointmatch/masterstationsimulation/store/preacceptancestore.cpp
    ${PMG_SELECTION_SOURCE}/projectdata/matching/refmatcher.cpp
    ${PMG_SELECTION_SOURCE}/pointmatch/sequenceforwarding/core/sequenceforwardingmapping.cpp
    ${PMG_SELECTION_SOURCE}/pointmatch/sequenceforwarding/core/sequenceforwarding.cpp
    ${PMG_SELECTION_SOURCE}/projectdata/matching/gatewaynetworkpolicy.cpp
    ${PMG_SELECTION_SOURCE}/store/metadata/configstore.cpp
    ${PMG_SELECTION_SOURCE}/store/metadata/passwordsecurity.cpp
    ${PMG_SELECTION_SOURCE}/store/metadata/projectstore.cpp
    ${PMG_SELECTION_SOURCE}/store/configuration/channelconfigstore.cpp
    ${PMG_SELECTION_SOURCE}/store/pointdata/iedstore.cpp
    ${PMG_SELECTION_SOURCE}/store/pointdata/pointtablestore.cpp
    ${PMG_SELECTION_SOURCE}/store/configuration/pointtableimportconfigstore.cpp
    ${PMG_SELECTION_SOURCE}/store/pointdata/mappingstore.cpp
    ${PMG_SELECTION_SOURCE}/store/configuration/pointmatchconfigstore.cpp
    ${PMG_SELECTION_SOURCE}/pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.cpp
    ${PMG_SELECTION_SOURCE}/pointmatch/stationremotecheck/store/backendverificationstore.cpp
    ${PMG_SELECTION_SOURCE}/pointmatch/sequenceforwarding/store/sequenceforwardingstore.cpp)
target_include_directories(pmg_sequenceforwardingselection_test PRIVATE
    ${PMG_SELECTION_CONTROLLER_ROOT} ${PMG_SELECTION_SOURCE}
    ${PMG_SELECTION_SOURCE}/pointmatch/sequenceforwarding/ui)
target_link_libraries(pmg_sequenceforwardingselection_test PRIVATE Qt5::Widgets Qt5::Sql Qt5::Test Qt5::Xml)
if(TARGET PowerComm::Data)
    target_link_libraries(pmg_sequenceforwardingselection_test PRIVATE PowerComm::Data)
else()
    # 独立测试直接编译公共解析器源文件，不复制实现，也不构建产品或协议库。
    set(_pmg_selection_legacy_core_dir "${PMG_SELECTION_SOURCE}/../../powercommcore")
    set(_pmg_selection_default_core_dir
        "${PMG_SELECTION_SOURCE}/../../powercommfoundation/core")
    if(DEFINED POWERCOMMCORE_SOURCE_DIR
            AND POWERCOMMCORE_SOURCE_DIR STREQUAL _pmg_selection_legacy_core_dir)
        set(POWERCOMMCORE_SOURCE_DIR "${_pmg_selection_default_core_dir}" CACHE PATH
            "PowerCommCore source root" FORCE)
    else()
        set(POWERCOMMCORE_SOURCE_DIR "${_pmg_selection_default_core_dir}" CACHE PATH
            "PowerCommCore source root")
    endif()
    unset(_pmg_selection_legacy_core_dir)
    unset(_pmg_selection_default_core_dir)
    target_sources(pmg_sequenceforwardingselection_test PRIVATE
        ${POWERCOMMCORE_SOURCE_DIR}/src/data/parser/rcdparser.cpp
        ${POWERCOMMCORE_SOURCE_DIR}/src/data/parser/rcdexpression.cpp
        ${POWERCOMMCORE_SOURCE_DIR}/src/common/textencoding.cpp)
    target_include_directories(pmg_sequenceforwardingselection_test PRIVATE
        ${POWERCOMMCORE_SOURCE_DIR}/include
        ${POWERCOMMCORE_SOURCE_DIR}/src/common)
endif()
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
if(WIN32)
    get_filename_component(PMG_SELECTION_QT_ROOT "${Qt5_DIR}/../../.." ABSOLUTE)
    set_tests_properties(sequenceforwardingselection PROPERTIES ENVIRONMENT
        "QT_QPA_PLATFORM=offscreen;QT_QPA_PLATFORM_PLUGIN_PATH=${PMG_SELECTION_QT_ROOT}/plugins/platforms")
else()
    set_tests_properties(sequenceforwardingselection PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
