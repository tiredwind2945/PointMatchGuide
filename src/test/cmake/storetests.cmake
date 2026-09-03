# store 模块测试目标。由 test/tests.cmake 统一引入。

add_executable(pmg_pointtablestore_test
    test/store/pointtablestoretest.cpp
    store/pointdata/pointtablestore.cpp
)
target_include_directories(pmg_pointtablestore_test PRIVATE
    ${PROJECT_SOURCE_DIR}

    ${PROJECT_SOURCE_DIR}/store
)
target_link_libraries(pmg_pointtablestore_test PRIVATE Qt5::Core Qt5::Sql)
set_target_properties(pmg_pointtablestore_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME pointtablestore COMMAND pmg_pointtablestore_test)

add_executable(pmg_storeintegration_test
    test/store/storeintegrationtest.cpp
    store/metadata/configstore.cpp
    store/pointdata/pointtablestore.cpp
    store/metadata/projectstore.cpp
)
target_include_directories(pmg_storeintegration_test PRIVATE
    ${PROJECT_SOURCE_DIR}

    ${PROJECT_SOURCE_DIR}/store
)
target_link_libraries(pmg_storeintegration_test PRIVATE Qt5::Core Qt5::Sql)
set_target_properties(pmg_storeintegration_test PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
add_test(NAME storeintegration COMMAND pmg_storeintegration_test)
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
