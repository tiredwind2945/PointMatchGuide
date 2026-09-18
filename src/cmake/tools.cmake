# “全部应用”中的独立工具及其专属 Core、Protocol 和 UI。
target_sources(pointmatchguide PRIVATE
    tools/filediff/filediffdialog.cpp
    tools/filediff/filediffdialog.ui
    tools/launcher/applauncherdialog.cpp
    tools/launcher/applauncherdialog.ui
    tools/iec104server/iec104serverdialog.cpp
    tools/iec104server/iec104serverdialog.ui
    tools/iec104client/iec104clientdialog.cpp
    tools/iec104client/iec104clientdialog.ui
    tools/filetransfer/ui/filetransferdialog.cpp
    tools/filetransfer/ui/filetransfercontroller.cpp
    tools/filetransfer/ui/filetransferdialog.ui
    tools/filetransfer/core/remotefileinfo.cpp
    tools/filetransfer/core/fileformatutil.cpp
    tools/filetransfer/core/filetransferstatemachine.cpp
    tools/networktool/ui/networktooldialog.cpp
    tools/networktool/ui/networktoolsettingsdialog.cpp
    tools/networktool/ui/networktoolcontroller.cpp
    tools/networktool/ui/networktooldialog.ui
    tools/networktool/ui/networktoolsettingsdialog.ui
    tools/networktool/core/networktooltypes.h
    tools/networktool/core/networktoolservices.h
    tools/networktool/core/networktoolservices.cpp
    tools/networktool/core/networktoolvalidation.cpp
)
