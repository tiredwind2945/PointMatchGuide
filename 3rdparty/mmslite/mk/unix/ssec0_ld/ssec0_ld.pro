include( $(MMS_ROOT)/lib/staticlib.pri )
TARGET=ssec0_ld
DEFINES	+= \
		MMS_LITE \
		DEBUG_SISCO
		
			
SOURCES += 	../../../security/ssec/ssecusr0.c\


			
INCLUDEPATH +=	\
			 ../../../inc	\
			 