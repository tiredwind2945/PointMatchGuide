cmake_minimum_required(VERSION 3.16)
# 可独立配置，仅构建数据库测试，不拉起产品或协议栈构建。
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(DatabaseLifecycleTest LANGUAGES CXX)
    enable_testing()
    find_package(Qt5 5.15 REQUIRED COMPONENTS Core Sql)
endif()
option(POINTMATCH_ENABLE_TEST_SECURITY "启用测试验收安全流程" OFF)
get_filename_component(PMG_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
add_executable(pmg_dbmanagerlifecycle_test
    dbmanagerlifecycletest.cpp
    ${PMG_SOURCE}/store/facade/dbmanager.cpp
    ${PMG_SOURCE}/pointmatch/masterstationsimulation/store/preacceptancestore.cpp
    ${PMG_SOURCE}/projectdata/mapping/mappingrebuild.cpp
    ${PMG_SOURCE}/projectdata/matching/refmatcher.cpp
    ${PMG_SOURCE}/pointmatch/sequenceforwarding/core/sequenceforwarding.cpp
    ${PMG_SOURCE}/projectdata/matching/gatewaynetworkpolicy.cpp
    ${PMG_SOURCE}/store/metadata/configstore.cpp
    ${PMG_SOURCE}/store/metadata/passwordsecurity.cpp
    ${PMG_SOURCE}/store/metadata/projectstore.cpp
    ${PMG_SOURCE}/store/configuration/channelconfigstore.cpp
    ${PMG_SOURCE}/store/configuration/pointtableimportconfigstore.cpp
    ${PMG_SOURCE}/store/pointdata/iedstore.cpp
    ${PMG_SOURCE}/store/pointdata/pointtablestore.cpp
    ${PMG_SOURCE}/store/pointdata/mappingstore.cpp
    ${PMG_SOURCE}/store/configuration/pointmatchconfigstore.cpp
    ${PMG_SOURCE}/pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.cpp
    ${PMG_SOURCE}/pointmatch/stationremotecheck/store/backendverificationstore.cpp
    ${PMG_SOURCE}/pointmatch/sequenceforwarding/store/sequenceforwardingstore.cpp
)
target_include_directories(pmg_dbmanagerlifecycle_test PRIVATE ${PMG_SOURCE})
if(TARGET PowerComm::Common)
    target_include_directories(pmg_dbmanagerlifecycle_test PRIVATE
        $<TARGET_PROPERTY:PowerComm::Common,INTERFACE_INCLUDE_DIRECTORIES>)
else()
    get_filename_component(POWERCOMM_COMMON_INCLUDE
        "${PMG_SOURCE}/../../powercommframework/core/include" ABSOLUTE)
    target_include_directories(pmg_dbmanagerlifecycle_test PRIVATE
        ${POWERCOMM_COMMON_INCLUDE})
endif()
target_link_libraries(pmg_dbmanagerlifecycle_test PRIVATE Qt5::Core Qt5::Sql)
target_compile_features(pmg_dbmanagerlifecycle_test PRIVATE cxx_std_17)
target_compile_definitions(pmg_dbmanagerlifecycle_test PRIVATE
    POINTMATCH_ENABLE_TEST_SECURITY=$<BOOL:${POINTMATCH_ENABLE_TEST_SECURITY}>)
if(MSVC)
    target_compile_options(pmg_dbmanagerlifecycle_test PRIVATE /utf-8)
endif()
set_target_properties(pmg_dbmanagerlifecycle_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME dbmanagerlifecycle COMMAND pmg_dbmanagerlifecycle_test)
set_tests_properties(dbmanagerlifecycle PROPERTIES TIMEOUT 30 LABELS "unit")
if(WIN32)
    set_property(TEST dbmanagerlifecycle PROPERTY ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt5::Core>")
endif()
get_filename_component(_qt5_root "${Qt5_DIR}/../../.." ABSOLUTE)
if(EXISTS "${_qt5_root}/plugins")
    set_tests_properties(dbmanagerlifecycle PROPERTIES
        ENVIRONMENT "QT_PLUGIN_PATH=${_qt5_root}/plugins")
endif()
