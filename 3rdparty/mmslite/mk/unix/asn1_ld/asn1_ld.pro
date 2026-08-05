include( $(MMS_ROOT)/lib/staticlib.pri )
TARGET=asn1_ld

LIBS += -L$(MMS_ROOT)/lib -lslog_ld

DEFINES	+= \
		MMS_LITE \
		DEBUG_SISCO
		
SOURCES += 	../../../src/ard_bool.c \
			../../../src/ard_bstr.c \
			../../../src/ard_btod.c \
			../../../src/ard_delm.c \
			../../../src/ard_flt.c \
			../../../src/ard_idnt.c \
			../../../src/ard_int.c \
			../../../src/ard_objd.c \
			../../../src/ard_ostr.c \
			../../../src/ard_strn.c \
			../../../src/ard_time.c \
			../../../src/ard_utc.c \
			../../../src/ard_vstr.c \
			../../../src/are_bool.c \
			../../../src/are_bstr.c \
			../../../src/are_btod.c \
			../../../src/are_delm.c \
			../../../src/are_flt.c \
			../../../src/are_int.c \
			../../../src/are_objd.c \
			../../../src/are_ostr.c \
			../../../src/are_time.c \
			../../../src/are_utc.c \
			../../../src/are_vstr.c \
			../../../src/asn1r.c \
			
INCLUDEPATH +=	\
			 ../../../inc	\
		