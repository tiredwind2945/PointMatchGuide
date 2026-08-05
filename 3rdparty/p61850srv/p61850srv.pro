NARI_ROOT=/usr/wiscom/tools/naritool
include($(MMS_ROOT)/lib/lib.pri)
TARGET = IEC61850srv
TRANSLATIONS += $$join(TARGET,,,_en.ts)
DEFINES+= P61850SRV_DLL
LIBS += -lIECmmssrv -L$$NARI_ROOT/dep/bin
QT+= xml network
CONFIG+=console debug
DESTDIR =$$NARI_ROOT/dep/bin
SOURCES += \
    p61850server.cpp \
    p6ied.cpp \
    p6ld.cpp \
    p6ln.cpp \
    p6data.cpp \
    p6model.cpp \
    p6fc.cpp \
    p6dataset.cpp \
    reporthandler.cpp \
    p6datahandler.cpp \
    p61850handler.cpp \
    controlhandler.cpp \
    loghandler.cpp \
    logthread.cpp \
    settinghandler.cpp \
    subscribehandler.cpp
HEADERS += \
    p61850srv_export.h \
    p61850server.h \
    p6ied.h \
    p6ld.h \
    p6ln.h \
    p6data.h \
    p6model.h \
    p6fc.h \
    p6dataset.h \
    reporthandler.h \
    p6datahandler.h \
    p61850handler.h \
    controlhandler.h \
    loghandler.h \
    logthread.h \
    settinghandler.h \
    subscribehandler.h

