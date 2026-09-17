# 跨模块测试的超时、标签和运行环境。由 test/tests.cmake 最后引入。

# 为本地与 CI 运行提供稳定的分类和失败上限。协议冒烟涉及异步服务启动，
# 超时单独放宽；纯逻辑测试应在较短时间内完成。
set_tests_properties(
    pointtype projectmode pointtablestore sequenceforwardingengine sequenceforwardingstore sequenceforwardingreport corelogic reportintegrity historyeventparser scdvalidator storeintegration schemacontract
    mappingrebuild scdversion iec61850clientdialog masterstationrowfilter
    modeslideshow columnfilter filterheader filetransfercore filetransferlifecycle
    networktoolvalidation networktoolcontroller iec61850networkvalidation iec61850networkrequestbuilder
    PROPERTIES TIMEOUT 30 LABELS "unit"
)
set_tests_properties(sequenceforwardingengine sequenceforwardingpolicy sequenceforwardingstore
    PROPERTIES TIMEOUT 30 LABELS "unit;sequenceforwarding")
if(WIN32)
    set_property(TEST filetransfercore filetransferlifecycle
        PROPERTY ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt5::Core>")
    set_property(TEST schemacontract storeintegration reportintegrity
        sequenceforwardingreport sequenceforwardingpdfreport sequenceforwardingreportbuilder
        PROPERTY ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt5::Core>")
endif()
set_tests_properties(sequenceforwardingpersistence
    PROPERTIES TIMEOUT 30 LABELS "integration;sequenceforwarding")
set_tests_properties(sequenceforwardingreport sequenceforwardingpdfreport
    PROPERTIES TIMEOUT 30 LABELS "smoke;report;sequenceforwarding")
# 报告只绘制到文件，不显示窗口；Windows 使用已部署的 qwindows 插件。
if(WIN32)
    set_tests_properties(sequenceforwardingreport sequenceforwardingpdfreport sequenceforwardingtable
        PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows")
else()
    set_tests_properties(sequenceforwardingreport sequenceforwardingpdfreport sequenceforwardingtable
        PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
set_tests_properties(iec104_smoke PROPERTIES TIMEOUT 60 LABELS "smoke;protocol")
set_tests_properties(uibusiness PROPERTIES
    TIMEOUT 30
    LABELS "ui;model"
)
if(WIN32)
    set_tests_properties(uibusiness PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=windows;QT_QPA_PLATFORM_PLUGIN_PATH=${DEP_ROOT}/bin/platforms")
else()
    set_tests_properties(uibusiness PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
set_tests_properties(modeslideshow PROPERTIES
    TIMEOUT 30
    LABELS "ui;widget"
    ENVIRONMENT "QT_QPA_PLATFORM=windows"
)
set_tests_properties(filterheader PROPERTIES
    TIMEOUT 30
    LABELS "ui;widget"
    ENVIRONMENT "QT_QPA_PLATFORM=windows"
)
if(WIN32)
    # 当前 Qt 5 Windows 部署仅包含 qwindows 平台插件，offscreen 会卡在初始化。
    set_tests_properties(iec61850clientdialog PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=windows;QT_QPA_PLATFORM_PLUGIN_PATH=${DEP_ROOT}/bin/platforms"
    )
    # 多配置生成器把测试程序放在 bin/Release，而 Qt 运行库部署在 bin。
    set_property(TEST iec61850clientdialog iec61850reportdecoder
        PROPERTY ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:${DEP_ROOT}/bin")
    set_tests_properties(iec61850networkconfigdialog iec61850receiverconfig PROPERTIES
        TIMEOUT 30 LABELS "ui;widget"
        ENVIRONMENT "QT_QPA_PLATFORM=windows;QT_QPA_PLATFORM_PLUGIN_PATH=${DEP_ROOT}/bin/platforms"
    )
else()
    set_tests_properties(iec61850clientdialog PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
    set_tests_properties(iec61850networkconfigdialog iec61850receiverconfig PROPERTIES
        TIMEOUT 30 LABELS "ui;widget"
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
endif()

# 左右网络控件与方案生成在同一回归内联动验证，保留上面的 UI 平台设置。
set_property(TEST iec61850receiverconfig APPEND PROPERTY LABELS integration)

# 构建树直接运行数据库测试时，QSQLITE 尚未由 windeployqt 复制到输出目录。
# 从 Qt5_DIR 推导原始插件目录，保证测试不依赖打包步骤。
get_filename_component(_qt5_root "${Qt5_DIR}/../../.." ABSOLUTE)
set(_qt5_plugin_dir "${_qt5_root}/plugins")
if(EXISTS "${_qt5_plugin_dir}")
    set_tests_properties(mappingrebuild storeintegration schemacontract sequenceforwardingstore sequenceforwardingpersistence PROPERTIES
        ENVIRONMENT "QT_PLUGIN_PATH=${_qt5_plugin_dir}"
    )
endif()
