include( $(MMS_ROOT)/lib/staticlib.pri )
TARGET=mem_ld

DEFINES	+= \
		MMS_LITE \
		DEBUG_SISCO
			
SOURCES += 	../../../src/mem_chks.c

INCLUDEPATH +=	\
			 ../../../inc	\
			 
                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                         