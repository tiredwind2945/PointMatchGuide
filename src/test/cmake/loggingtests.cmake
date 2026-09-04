# logging 模块测试目标。由 test/tests.cmake 统一引入。

add_executable(pmg_asynclogwriter_test
    test/logging/asynclogwritertest.cpp
    logging/asynclogwriter.cpp
    logging/logcategories.cpp
    logging/logmanager.cpp
    logging/performancelog.cpp
    logging/performancemonitor.cpp
    platform/diagnostics/processmetrics.cpp)
target_include_directories(pmg_asynclogwriter_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_asynclogwriter_test PRIVATE Qt5::Core Qt5::Test Threads::Threads)
if(WIN32)
    target_link_libraries(pmg_asynclogwriter_test PRIVATE psapi)
endif()
set_target_properties(pmg_asynclogwriter_test PROPERTIES AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME asynclogwriter COMMAND pmg_asynclogwriter_test)
set_tests_properties(asynclogwriter PROPERTIES TIMEOUT 30 LABELS "logging;integration;stress")
