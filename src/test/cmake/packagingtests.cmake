# Shell 行为回归不需要编译目标，也不启动主程序。
if(UNIX AND NOT APPLE)
    find_program(PMG_BASH_EXECUTABLE NAMES bash REQUIRED)
    add_test(NAME linuxpackagingdependencies
        COMMAND "${PMG_BASH_EXECUTABLE}"
            "${CMAKE_CURRENT_LIST_DIR}/../packaging/linuxdependenciestest.sh")
    set_tests_properties(linuxpackagingdependencies PROPERTIES TIMEOUT 30 LABELS "packaging")
endif()
if(WIN32)
    find_program(PMG_POWERSHELL_EXECUTABLE NAMES powershell REQUIRED)
    add_test(NAME windowspackagingdependencies
        COMMAND "${PMG_POWERSHELL_EXECUTABLE}" -NoProfile -ExecutionPolicy Bypass
            -File "${CMAKE_CURRENT_LIST_DIR}/../packaging/windowsdependenciestest.ps1")
    set_tests_properties(windowspackagingdependencies PROPERTIES TIMEOUT 30 LABELS "packaging")
endif()
