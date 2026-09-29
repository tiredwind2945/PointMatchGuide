cmake_minimum_required(VERSION 3.16)
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(OperationAuthorizationTest LANGUAGES CXX)
    enable_testing()
    find_package(Qt5 5.15 REQUIRED COMPONENTS Core Sql Widgets Test)
    add_subdirectory(../../store/dbmanagerlifecycle dbmanagerlifecycle)
endif()
get_filename_component(PMG_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
get_target_property(_authorization_store_sources pmg_dbmanagerlifecycle_test SOURCES)
list(FILTER _authorization_store_sources EXCLUDE REGEX "dbmanagerlifecycletest\\.cpp$")
add_executable(pmg_operationauthorization_test
    operationauthorizationtest.cpp
    ${PMG_SOURCE}/ui/helpers/operationauthorizationfilter.cpp
    ${_authorization_store_sources})
target_include_directories(pmg_operationauthorization_test PRIVATE
    $<TARGET_PROPERTY:pmg_dbmanagerlifecycle_test,INCLUDE_DIRECTORIES>)
target_compile_definitions(pmg_operationauthorization_test PRIVATE
    POINTMATCH_ENABLE_TEST_SECURITY=$<BOOL:${POINTMATCH_ENABLE_TEST_SECURITY}>)
target_compile_features(pmg_operationauthorization_test PRIVATE cxx_std_17)
target_link_libraries(pmg_operationauthorization_test PRIVATE Qt5::Widgets Qt5::Sql Qt5::Test)
set_target_properties(pmg_operationauthorization_test PROPERTIES AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
if(MSVC)
    target_compile_options(pmg_operationauthorization_test PRIVATE /utf-8)
endif()
add_test(NAME operationauthorization COMMAND pmg_operationauthorization_test)
set_tests_properties(operationauthorization PROPERTIES TIMEOUT 60
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
if(WIN32)
    set_tests_properties(operationauthorization PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows")
    set_property(TEST operationauthorization PROPERTY ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt5::Core>")
endif()
get_filename_component(_authorization_qt_root "${Qt5_DIR}/../../.." ABSOLUTE)
if(EXISTS "${_authorization_qt_root}/plugins")
    set_property(TEST operationauthorization APPEND PROPERTY ENVIRONMENT
        "QT_PLUGIN_PATH=${_authorization_qt_root}/plugins")
endif()
