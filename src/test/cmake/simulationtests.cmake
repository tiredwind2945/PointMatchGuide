# simulation 模块测试目标。由 test/tests.cmake 统一引入。

add_executable(pmg_simu104eventpolicy_test
    test/simulation/simu104eventpolicytest.cpp
)
target_include_directories(pmg_simu104eventpolicy_test PRIVATE

)
target_link_libraries(pmg_simu104eventpolicy_test PRIVATE Qt5::Core)
set_target_properties(pmg_simu104eventpolicy_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME simu104eventpolicy COMMAND pmg_simu104eventpolicy_test)

add_executable(pmg_simu104framepolicy_test
    test/simulation/simu104framepolicytest.cpp
)
target_include_directories(pmg_simu104framepolicy_test PRIVATE

)
target_link_libraries(pmg_simu104framepolicy_test PRIVATE Qt5::Core)
set_target_properties(pmg_simu104framepolicy_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME simu104framepolicy COMMAND pmg_simu104framepolicy_test)

add_executable(pmg_simu61850framepolicy_test
    test/simulation/simu61850framepolicytest.cpp
)
target_include_directories(pmg_simu61850framepolicy_test PRIVATE

)
target_link_libraries(pmg_simu61850framepolicy_test PRIVATE Qt5::Core)
set_target_properties(pmg_simu61850framepolicy_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME simu61850framepolicy COMMAND pmg_simu61850framepolicy_test)

add_executable(pmg_simu104mappingpolicy_test
    test/simulation/simu104mappingpolicytest.cpp
)
target_include_directories(pmg_simu104mappingpolicy_test PRIVATE

)
target_link_libraries(pmg_simu104mappingpolicy_test PRIVATE Qt5::Core)
set_target_properties(pmg_simu104mappingpolicy_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME simu104mappingpolicy COMMAND pmg_simu104mappingpolicy_test)

add_executable(pmg_simu104commandpolicy_test
    test/simulation/simu104commandpolicytest.cpp
)
target_include_directories(pmg_simu104commandpolicy_test PRIVATE

)
target_link_libraries(pmg_simu104commandpolicy_test PRIVATE Qt5::Core)
set_target_properties(pmg_simu104commandpolicy_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME simu104commandpolicy COMMAND pmg_simu104commandpolicy_test)

add_executable(pmg_iec61850simuhelper_test
    test/simulation/iec61850simuhelpertest.cpp
    simulation/core/simu61850pointbuilder.cpp
)
target_include_directories(pmg_iec61850simuhelper_test PRIVATE
    ${PROJECT_SOURCE_DIR}/simulation/models

    ${PROJECT_SOURCE_DIR}
)
target_link_libraries(pmg_iec61850simuhelper_test PRIVATE
    Qt5::Core Qt5::Test PowerComm::Data)
add_test(NAME iec61850simuhelper COMMAND pmg_iec61850simuhelper_test)

add_executable(pmg_simulationpointbuilder_test
    test/simulation/simulationpointbuildertest.cpp
    simulation/core/simu104pointbuilder.cpp
    simulation/core/simu61850pointbuilder.cpp
)
target_include_directories(pmg_simulationpointbuilder_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_simulationpointbuilder_test PRIVATE
    Qt5::Core Qt5::Test PowerComm::Data)
set_target_properties(pmg_simulationpointbuilder_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME simulationpointbuilder COMMAND pmg_simulationpointbuilder_test -o -,txt)
