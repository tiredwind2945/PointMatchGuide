# logging 模块测试目标。由 test/tests.cmake 统一引入。

add_executable(pmg_loggingintegration_test
    test/logging/asynclogwritertest.cpp
    logging/logconfiguration.cpp
    logging/logcategories.cpp
    logging/performancelog.cpp
    logging/performancemonitor.cpp
    platform/diagnostics/processmetrics.cpp)
target_include_directories(pmg_loggingintegration_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_loggingintegration_test PRIVATE
    Qt5::Core Qt5::Test Threads::Threads PowerComm::Common PowerComm::Logging)
if(WIN32)
    target_link_libraries(pmg_loggingintegration_test PRIVATE psapi)
endif()
set_target_properties(pmg_loggingintegration_test PROPERTIES AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME loggingintegration COMMAND pmg_loggingintegration_test)
set_tests_properties(loggingintegration PROPERTIES
    TIMEOUT 30
    LABELS "logging;integration;stress"
    ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt5::Core>")
