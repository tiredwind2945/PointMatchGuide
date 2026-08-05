include( $(MMS_ROOT)/lib/staticlib.pri )
TARGET=mmsle_ld


DEFINES	+= \
		MMS_LITE \
		DEBUG_SISCO
		
			
SOURCES += 	../../../src/mms_ced1.c \
			../../../src/mms_ced2.c \
			../../../src/rq_altec.c \
			../../../src/rq_altee.c \
			../../../src/rq_crepi.c \
			../../../src/rq_defea.c \
			../../../src/rq_defec.c \
			../../../src/rq_defsc.c \
			../../../src/rq_defse.c \
			../../../src/rq_defty.c \
			../../../src/rq_defva.c \
			../../../src/rq_defvl.c \
			../../../src/rq_deldo.c \
			../../../src/rq_delea.c \
			../../../src/rq_delec.c \
			../../../src/rq_delee.c \
			../../../src/rq_delpi.c \
			../../../src/rq_delse.c \
			../../../src/rq_delty.c \
			../../../src/rq_delva.c \
			../../../src/rq_delvl.c \
			../../../src/rq_downl.c \
			../../../src/rq_fclos.c \
			../../../src/rq_fdele.c \
			../../../src/rq_fdir.c \
			../../../src/rq_fopen.c \
			../../../src/rq_fread.c \
			../../../src/rq_frena.c \
			../../../src/rq_getae.c \
			../../../src/rq_getas.c \
			../../../src/rq_getsc.c \
			../../../src/rq_initd.c \
			../../../src/rq_initu.c \
			../../../src/rq_input.c \
			../../../src/rq_jcrea.c \
			../../../src/rq_jdele.c \
			../../../src/rq_jinit.c \
			../../../src/rq_jread.c \
			../../../src/rq_jstat.c \
			../../../src/rq_jwrit.c \
			../../../src/rq_kill.c \
			../../../src/rq_loadd.c \
			../../../src/rq_obtfi.c \
			../../../src/rq_outpu.c \
			../../../src/rq_rddwn.c \
			../../../src/rq_rdupl.c \
			../../../src/rq_relct.c \
			../../../src/rq_renam.c \
			../../../src/rq_reset.c \
			../../../src/rq_resum.c \
			../../../src/rq_rsent.c \
			../../../src/rq_rspoo.c \
			../../../src/rq_rssta.c \
			../../../src/rq_start.c \
			../../../src/rq_stop.c \
			../../../src/rq_store.c \
			../../../src/rq_takec.c \
			../../../src/rq_termd.c \
			../../../src/rq_termu.c \
			../../../src/rq_uploa.c \
			../../../src/rs_altec.c \
			../../../src/rs_altee.c \
			../../../src/rs_crepi.c \
			../../../src/rs_defea.c \
			../../../src/rs_defec.c \
			../../../src/rs_defsc.c \
			../../../src/rs_defse.c \
			../../../src/rs_defty.c \
			../../../src/rs_defva.c \
			../../../src/rs_defvl.c \
			../../../src/rs_deldo.c \
			../../../src/rs_delea.c \
			../../../src/rs_delec.c \
			../../../src/rs_delee.c \
			../../../src/rs_delpi.c \
			../../../src/rs_delse.c \
			../../../src/rs_delty.c \
			../../../src/rs_delva.c \
			../../../src/rs_delvl.c \
			../../../src/rs_downl.c \
			../../../src/rs_fclos.c \
			../../../src/rs_fdele.c \
			../../../src/rs_fdir.c \
			../../../src/rs_fopen.c \
			../../../src/rs_fread.c \
			../../../src/rs_frena.c \
			../../../src/rs_getae.c \
			../../../src/rs_getas.c \
			../../../src/rs_getsc.c \
			../../../src/rs_initd.c \
			../../../src/rs_initu.c \
			../../../src/rs_input.c \
			../../../src/rs_jcrea.c \
			../../../src/rs_jdele.c \
			../../../src/rs_jinit.c \
			../../../src/rs_jread.c \
			../../../src/rs_jstat.c \
			../../../src/rs_jwrit.c \
			../../../src/rs_kill.c \
			../../../src/rs_loadd.c \
			../../../src/rs_obtfi.c \
			../../../src/rs_outpu.c \
			../../../src/rs_rddwn.c \
			../../../src/rs_rdupl.c \
			../../../src/rs_relct.c \
			../../../src/rs_renam.c \
			../../../src/rs_reset.c \
			../../../src/rs_resum.c \
			../../../src/rs_rsent.c \
			../../../src/rs_rspoo.c \
			../../../src/rs_rssta.c \
			../../../src/rs_start.c \
			../../../src/rs_stop.c \
			../../../src/rs_store.c \
			../../../src/rs_takec.c \
			../../../src/rs_termd.c \
			../../../src/rs_termu.c \
			../../../src/rs_uploa.c \

			
INCLUDEPATH +=	\
			 ../../../inc	\
			 


                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                        