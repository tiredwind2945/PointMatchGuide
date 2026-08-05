include( $(MMS_ROOT)/lib/staticlib.pri )
TARGET=mmsl_ld

DEFINES	+= \
		MMS_LITE \
		DEBUG_SISCO
		
			
SOURCES += 	../../../src/mms_adl.c \
		../../../src/mms_alta.c \
		../../../src/mms_aref.c \
		../../../src/mms_ced.c \
		../../../src/mms_ced3.c \
		../../../src/mms_ced4.c \
		../../../src/mms_ced5.c \
		../../../src/mms_ced6.c \
		../../../src/mms_ced7.c \
		../../../src/mms_err.c \
		../../../src/mms_err2.c \
		../../../src/mms_err3.c \
		../../../src/mms_err4.c \
		../../../src/mms_rej.c \
		../../../src/mms_rtaa.c \
		../../../src/mms_tdef.c \
		../../../src/mmscancl.c \
		../../../src/mmsconcl.c \
		../../../src/mmsdata.c \
		../../../src/mmsdatat.c \
		../../../src/mmsdec.c \
		../../../src/mmsdtext.c \
		../../../src/mmsinit.c \
		../../../src/mmsl_fin.c \
		../../../src/mmslvar.c \
		../../../src/mmsstat.c \
		../../../src/ms_ext.c \
		../../../src/ms_size.c \
		../../../src/ms_tdef.c \
		../../../src/ms_tdef2.c \
		../../../src/ms_tdef4.c \
		../../../src/msdataas.c \
		../../../src/rq_ackev.c \
		../../../src/rq_cancl.c \
		../../../src/rq_concl.c \
		../../../src/rq_defee.c \
		../../../src/rq_evnot.c \
		../../../src/rq_getcl.c \
		../../../src/rq_getdo.c \
		../../../src/rq_getea.c \
		../../../src/rq_getec.c \
		../../../src/rq_getee.c \
		../../../src/rq_getpi.c \
		../../../src/rq_getty.c \
		../../../src/rq_getva.c \
		../../../src/rq_getvl.c \
		../../../src/rq_ident.c \
		../../../src/rq_info.c \
		../../../src/rq_init.c \
		../../../src/rq_namel.c \
		../../../src/rq_read.c \
		../../../src/rq_repea.c \
		../../../src/rq_repec.c \
		../../../src/rq_repee.c \
		../../../src/rq_stat.c \
		../../../src/rq_trige.c \
		../../../src/rq_ustat.c \
		../../../src/rq_write.c \
		../../../src/rs_ackev.c \
		../../../src/rs_cancl.c \
		../../../src/rs_concl.c \
		../../../src/rs_defee.c \
		../../../src/rs_evnot.c \
		../../../src/rs_getcl.c \
		../../../src/rs_getdo.c \
		../../../src/rs_getea.c \
		../../../src/rs_getec.c \
		../../../src/rs_getee.c \
		../../../src/rs_getpi.c \
		../../../src/rs_getty.c \
		../../../src/rs_getva.c \
		../../../src/rs_getvl.c \
		../../../src/rs_ident.c \
		../../../src/rs_info.c \
		../../../src/rs_init.c \
		../../../src/rs_namel.c \
		../../../src/rs_read.c \
		../../../src/rs_repea.c \
		../../../src/rs_repec.c \
		../../../src/rs_repee.c \
		../../../src/rs_stat.c \
		../../../src/rs_trige.c \
		../../../src/rs_ustat.c \
		../../../src/rs_write.c \

			
INCLUDEPATH +=	\
			 ../../../inc	\
			 
