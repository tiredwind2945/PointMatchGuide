# ui 模块测试目标。由 test/tests.cmake 统一引入。

add_executable(pmg_support_test
    test/ui/supporttest.cpp
    logging/logarchive.cpp
    ui/components/qrtransfer/qrframeimage.cpp
    ui/controllers/helpmenu.cpp
    ui/dialogs/logexportdialog.cpp
    ui/dialogs/logexportdialog.ui
    ui/dialogs/qrsenddialog.cpp
    ui/dialogs/qrsenddialog.ui)
target_include_directories(pmg_support_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_support_test PRIVATE Qt5::Core Qt5::Widgets Qt5::GuiPrivate
    Qt5::Concurrent Qt5::Test PowerComm::QrTransfer ZXing::ZXing Threads::Threads)
add_test(NAME support COMMAND pmg_support_test -o "${CMAKE_BINARY_DIR}/support-results.txt,txt")
set_tests_properties(support PROPERTIES TIMEOUT 60 LABELS "ui;logging;integration")
if(WIN32)
    # Qt 5.15 Windows QMessageBox requires the native platform backend.
    set_tests_properties(support PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows")
else()
    set_tests_properties(support PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

add_subdirectory(test/ui/themepreview)
add_subdirectory(test/ui/importux)
add_executable(pmg_uibusiness_test
    test/ui/uibusinesstest.cpp
    ui/models/mappingmodel.cpp
    ui/models/columnfilterproxymodel.cpp
    ui/models/mappingfilterproxy.cpp
    pointmatch/common/core/projectmode.cpp
    pointmatch/common/ui/projectmodedialog.cpp
    pointmatch/common/ui/projectmodedialog.ui
    ui/dialogs/projecteditdialog.cpp
    ui/dialogs/projecteditdialog.ui
    ui/widgets/modeslideshow/modecard.cpp
    ui/widgets/modeslideshow/modeslideshow.cpp
    pointmatchguide.qrc
)
target_include_directories(pmg_uibusiness_test PRIVATE
    ${PROJECT_SOURCE_DIR}

    ${PROJECT_SOURCE_DIR}/ui/models
    ${PROJECT_SOURCE_DIR}/ui/dialogs
    ${PROJECT_SOURCE_DIR}/ui/widgets
    ${PROJECT_SOURCE_DIR}/ui/widgets/modeslideshow
)
target_link_libraries(pmg_uibusiness_test PRIVATE
    Qt5::Core
    Qt5::Gui
    Qt5::Widgets
    Qt5::Xml
    Qt5::Test
    PowerComm::Data
)
add_test(NAME uibusiness COMMAND pmg_uibusiness_test)

add_executable(pmg_modeslideshow_test
    test/ui/modeslideshowtest.cpp
    ui/widgets/modeslideshow/modecard.cpp
    ui/widgets/modeslideshow/modeslideshow.cpp
)
target_include_directories(pmg_modeslideshow_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/ui/widgets
    ${PROJECT_SOURCE_DIR}/ui/widgets/modeslideshow
)
target_link_libraries(pmg_modeslideshow_test PRIVATE
    Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Test)
set_target_properties(pmg_modeslideshow_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME modeslideshow COMMAND pmg_modeslideshow_test)

add_executable(pmg_columnfilter_test
    test/ui/columnfiltertest.cpp
    ui/models/columnfilterproxymodel.cpp
)
target_include_directories(pmg_columnfilter_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/ui/models
)
target_link_libraries(pmg_columnfilter_test PRIVATE Qt5::Core Qt5::Test)
set_target_properties(pmg_columnfilter_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME columnfilter COMMAND pmg_columnfilter_test)

add_executable(pmg_filterheader_test
    test/ui/filterheaderviewtest.cpp
    ui/widgets/filterheaderview.cpp
)
target_include_directories(pmg_filterheader_test PRIVATE
    ${PROJECT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/ui/widgets
)
target_link_libraries(pmg_filterheader_test PRIVATE
    Qt5::Core Qt5::Gui Qt5::Widgets Qt5::Test)
set_target_properties(pmg_filterheader_test PROPERTIES
    AUTOMOC ON AUTOUIC OFF AUTORCC OFF)
add_test(NAME filterheader COMMAND pmg_filterheader_test)


# 工程入口集成回归：真实对话框与临时 SQLite，不启动主窗口或协议服务。
get_target_property(PMG_PROJECT_MANAGER_STORE_SOURCES pmg_dbmanagerlifecycle_test SOURCES)
list(FILTER PMG_PROJECT_MANAGER_STORE_SOURCES EXCLUDE REGEX "dbmanagerlifecycletest\\.cpp$")
add_executable(pmg_projectmanager_test
    test/ui/projectmanagertest.cpp
    ${PMG_PROJECT_MANAGER_STORE_SOURCES}
    ui/dialogs/projectmanagerdialog.cpp
    ui/dialogs/projectmanagerdialog.h
    ui/dialogs/projectmanagerdialog.ui
    ui/dialogs/projecteditdialog.cpp
    ui/dialogs/projecteditdialog.ui
    pointmatch/common/core/projectmode.cpp
    pointmatch/common/ui/projectmodedialog.cpp
    pointmatch/common/ui/projectmodedialog.ui
    ui/widgets/modeslideshow/modecard.cpp
    ui/widgets/modeslideshow/modeslideshow.cpp
    ui/theme/apptheme.cpp
    ui/theme/themedicon.cpp
    ui/theme/thememanager.cpp
    ui/theme/themestyle.cpp
    ui/widgets/themepreviewbutton.cpp
    ui/widgets/wrappinglabel.cpp
    pointmatchguide.qrc)
target_include_directories(pmg_projectmanager_test PRIVATE ${PROJECT_SOURCE_DIR})
target_link_libraries(pmg_projectmanager_test PRIVATE Qt5::Widgets Qt5::Sql Qt5::Test PowerComm::Data)
add_test(NAME projectmanager COMMAND pmg_projectmanager_test -o -,txt)
set_tests_properties(projectmanager PROPERTIES TIMEOUT 60 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
if(WIN32)
    # Qt 5.15 Windows 的 QMessageBox 需要原生平台后端（与 support 回归一致）。
    set_tests_properties(projectmanager PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows")
endif()
