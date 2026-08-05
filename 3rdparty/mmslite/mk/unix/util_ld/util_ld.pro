include( $(MMS_ROOT)/lib/staticlib.pri )
TARGET=util_ld

DEFINES	+= \
		MMS_LITE \
		DEBUG_SISCO\
		S_MT_SUPPORT
		
			
SOURCES += 	../../../src/cfg_util.c \
			../../../src/genlists.c \
			../../../src/glbsem.c \
			../../../src/stime.c \
			../../../src/str_util.c \
			../../../src/sx_axs4d.c \
			../../../src/sx_data.c \
			../../../src/sx_dec.c \
			../../../src/sx_enc.c \
			../../../src/time_str.c \

unix {
  SOURCES += ../../../src/glbsem_unix.c 
}
win32{
        SOURCES +=  ../../../src/glbsem_w32.c\
                    ../../../src/msjexhnd.cpp
        DEFINES += _UNICODE
}
			
INCLUDEPATH +=	\
			 ../../../inc	\
			 
