# Shell 行为回归不需要编译目标，也不启动主程序。
if(UNIX AND NOT APPLE)
    find_program(PMG_BASH_EXECUTABLE NAMES bash REQUIRED)
    add_test(NAME linuxpackagingdependencies
        COMMAND "${PMG_BASH_EXECUTABLE}"
            "${CMAKE_CURRENT_LIST_DIR}/../packaging/linuxdependenciestest.sh")
    add_test(NAME linuxqmlpackaging
        COMMAND "${PMG_BASH_EXECUTABLE}"
            "${CMAKE_CURRENT_LIST_DIR}/../packaging/linuxpackagingtest.sh")
    add_test(NAME linuxreleasepipeline
        COMMAND "${PMG_BASH_EXECUTABLE}"
            "${CMAKE_CURRENT_LIST_DIR}/../packaging/cipipelinetest.sh")
    find_program(PMG_PYTHON_EXECUTABLE NAMES python3 REQUIRED)
    add_test(NAME linuxpackagingabi
        COMMAND "${PMG_PYTHON_EXECUTABLE}"
            "${CMAKE_CURRENT_LIST_DIR}/../packaging/linuxabitest.py")
    set_tests_properties(linuxpackagingdependencies linuxqmlpackaging linuxreleasepipeline linuxpackagingabi
        PROPERTIES TIMEOUT 60 LABELS "packaging")
endif()
