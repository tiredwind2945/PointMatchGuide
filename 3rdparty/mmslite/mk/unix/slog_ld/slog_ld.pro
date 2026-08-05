include( $(MMS_ROOT)/lib/staticlib.pri )
TARGET=slog_ld

DEFINES	+= \
		MMS_LITE \
		DEBUG_SISCO
		
			
SOURCES += 	../../../src/qmem.c \
			../../../src/slog.c \
			../../../src/slogfil.c \
			../../../src/sloghex.c \
			../../../src/slogipcs.c \
			../../../src/slogmem.c

			
INCLUDEPATH +=	\
			 ../../../inc	\
			 
			 
