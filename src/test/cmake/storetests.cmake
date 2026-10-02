# store 模块测试目标。由 test/tests.cmake 统一引入。

add_executable(pmg_pointtablestore_test
    test/store/pointtablestoretest.cpp
    store/pointdata/pointtablestore.cpp
)
target_include_directories(pmg_pointtablestore_test PRIVATE
    ${PROJECT_SOURCE_DIR}

    ${PROJECT_SOURCE_DIR}/store
)
target_link_libraries(pmg_pointtablestore_test PRIVATE Qt5::Core Qt5::Sql PowerComm::Common)
set_target_properties(pmg_pointtablestore_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME pointtablestore COMMAND pmg_pointtablestore_test)

add_executable(pmg_storeintegration_test
    test/store/storeintegrationtest.cpp
    store/metadata/configstore.cpp
    store/metadata/passwordsecurity.cpp
    store/pointdata/iedstore.cpp
    store/pointdata/pointtablestore.cpp
    store/pointdata/mappingstore.cpp
    store/metadata/projectstore.cpp
)
target_include_directories(pmg_storeintegration_test PRIVATE
    ${PROJECT_SOURCE_DIR}

    ${PROJECT_SOURCE_DIR}/store
)
target_link_libraries(pmg_storeintegration_test PRIVATE Qt5::Core Qt5::Sql PowerComm::Common)
set_target_properties(pmg_storeintegration_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME storeintegration COMMAND pmg_storeintegration_test)

add_executable(pmg_schemacontract_test
    test/store/schemacontracttest.cpp
    pointmatch/masterstationsimulation/store/preacceptancestore.cpp
    store/metadata/configstore.cpp
    store/metadata/passwordsecurity.cpp
    store/metadata/projectstore.cpp
    store/configuration/channelconfigstore.cpp
    store/configuration/pointmatchconfigstore.cpp
    store/configuration/pointtableimportconfigstore.cpp
    store/pointdata/iedstore.cpp
    store/pointdata/pointtablestore.cpp
    store/pointdata/mappingstore.cpp
    pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.cpp
    pointmatch/stationremotecheck/store/backendverificationstore.cpp
    projectdata/matching/gatewaynetworkpolicy.cpp
    pointmatch/sequenceforwarding/core/sequenceforwarding.cpp
    pointmatch/sequenceforwarding/store/sequenceforwardingstore.cpp
)
target_include_directories(pmg_schemacontract_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_schemacontract_test PRIVATE Qt5::Core Qt5::Sql PowerComm::Common)
file(TO_CMAKE_PATH "${PROJECT_SOURCE_DIR}/../database" PMG_DATABASE_DIR)
target_compile_definitions(pmg_schemacontract_test PRIVATE
    PMG_DATABASE_DIR="${PMG_DATABASE_DIR}")
set_target_properties(pmg_schemacontract_test PROPERTIES
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME schemacontract COMMAND pmg_schemacontract_test)

add_subdirectory(test/store/dbmanagerlifecycle)
add_executable(pmg_channelconfigstoredualnetwork_test
    test/store/channelconfigstoredualnetworktest.cpp
    store/configuration/channelconfigstore.cpp
    platform/network/common/iec61850receiverconfig.cpp
    platform/network/common/iec61850networkvalidation.cpp
)
target_include_directories(pmg_channelconfigstoredualnetwork_test PRIVATE
    ${PROJECT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/store)
target_link_libraries(pmg_channelconfigstoredualnetwork_test PRIVATE
    Qt5::Core Qt5::Sql Qt5::Network)
set_target_properties(pmg_channelconfigstoredualnetwork_test PROPERTIES
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME channelconfigstoredualnetwork COMMAND pmg_channelconfigstoredualnetwork_test)
