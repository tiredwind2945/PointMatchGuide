NARI_ROOT=/usr/wiscom/tools/naritool
include( $(MMS_ROOT)/lib/lib.pri )
QT += gui core widgets
DESTDIR =$$NARI_ROOT/dep/bin
TARGET = IECmmssrv
TRANSLATIONS += $$join(TARGET,,,_en.ts)

DEFINES	+= MMSSRV_DLL DEBUG_SISCO MMS_LITE ETHERNET MOSI LEAN_T S_MT_SUPPORT

LIBS	+= -lmvls_ld  -lmmsle_ld -lmmsl_ld  -lositcps_ld -lslog_ld -lssec0_ld -lasn1_ld -lutil_ld -lmem_ld

win32{
 LIBS +=       -lws2_32 -lwinmm
}

win64{
 LIBS +=       -lws2_32 -lwinmm
}

INCLUDEPATH += . .. $MMS_ROOT/inc/tool

SOURCES	+= \
    ../mmssrc/event.c \
    ../mmssrc/mvl_acse.c \
    ../mmssrc/mmsop_en.c \
    ../mmssrc/reject.c \
    ../mmssrc/mvlop_en.c \
    ../mmssrc/mvl_usr.cpp \
    mvl_server.cpp \
    ../mmssrc/mmseventthread.cpp \
    mmsserver.cpp \
    mmsdata.cpp \
    mmsdataset.cpp \
    ../mmssrc/mmshandler.cpp \
    mmssrvdata.cpp

HEADERS	+= \
    ../mmssrc/mmseventthread.h \
    mmsserver.h \
    mmssrv_export.h \
    mmsdata.h \
    mmsdataset.h \
   ../mmssrc/mmshandler.h \
    mmsop_en.h \
    mmssrvdata.h

INCLUDEPATH += ../mmslite/inc ../mmssrc

QT += network

