cmake_minimum_required(VERSION 3.16)
# 可独立配置，仅构建数据库测试，不拉起产品或协议栈构建。
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(DatabaseLifecycleTest LANGUAGES CXX)
    enable_testing()
    find_package(Qt5 5.15 REQUIRED COMPONENTS Core Sql)
endif()
get_filename_component(PMG_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
add_executable(pmg_dbmanagerlifecycle_test
    ../dbmanagerlifecycletest.cpp
    ${PMG_SOURCE}/core/dbmanager.cpp
    ${PMG_SOURCE}/core/refmatcher.cpp
    ${PMG_SOURCE}/core/sequenceforwarding.cpp
    ${PMG_SOURCE}/core/gatewaynetworkpolicy.cpp
    ${PMG_SOURCE}/store/configstore.cpp
    ${PMG_SOURCE}/store/projectstore.cpp
    ${PMG_SOURCE}/store/channelconfigstore.cpp
    ${PMG_SOURCE}/store/iedstore.cpp
    ${PMG_SOURCE}/store/pointtablestore.cpp
    ${PMG_SOURCE}/store/mappingstore.cpp
    ${PMG_SOURCE}/store/pointmatchconfigstore.cpp
    ${PMG_SOURCE}/store/masterstationpointmatchstore.cpp
    ${PMG_SOURCE}/store/backendverificationstore.cpp
    ${PMG_SOURCE}/store/sequenceforwardingstore.cpp
)
target_include_directories(pmg_dbmanagerlifecycle_test PRIVATE ${PMG_SOURCE} ${PMG_SOURCE}/core)
target_link_libraries(pmg_dbmanagerlifecycle_test PRIVATE Qt5::Core Qt5::Sql)
target_compile_features(pmg_dbmanagerlifecycle_test PRIVATE cxx_std_17)
if(MSVC)
    target_compile_options(pmg_dbmanagerlifecycle_test PRIVATE /utf-8)
endif()
set_target_properties(pmg_dbmanagerlifecycle_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME dbmanagerlifecycle COMMAND pmg_dbmanagerlifecycle_test)
