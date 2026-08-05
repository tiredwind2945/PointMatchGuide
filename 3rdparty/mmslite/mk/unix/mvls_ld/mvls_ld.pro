include( $(MMS_ROOT)/lib/staticlib.pri )
TARGET=mvls_ld
DEFAULTCODEC = GB2312

DEFINES	+= \
		MMS_LITE \
			USE_MANUFACTURED_OBJS \
			DEBUG_SISCO
		
			
SOURCES += 	../../../mvl/src/c_concl.c \
		../../../mvl/src/c_defvl.c \
		../../../mvl/src/c_delvl.c \
		../../../mvl/src/c_fclose.c \
		../../../mvl/src/c_fdel.c \
		../../../mvl/src/c_fdir.c \
		../../../mvl/src/c_fget.c \
		../../../mvl/src/c_fopen.c \
		../../../mvl/src/c_fread.c \
		../../../mvl/src/c_fren.c \
		../../../mvl/src/c_getdom.c \
		../../../mvl/src/c_getnam.c \
		../../../mvl/src/c_getvar.c \
		../../../mvl/src/c_getvla.c \
		../../../mvl/src/c_ident.c \ 
		../../../mvl/src/c_info.c \
		../../../mvl/src/c_jinit.c \
		../../../mvl/src/c_jread.c \
		../../../mvl/src/c_jstat.c \
		../../../mvl/src/c_obtfi.c \
		../../../mvl/src/c_read.c \
		../../../mvl/src/c_status.c \
		../../../mvl/src/c_ustat.c \
		../../../mvl/src/c_write.c \
		../../../mvl/src/mvl_buf.c \
		../../../mvl/src/mvl_ijou.c \
		../../../mvl/src/mvl_obj.c \
		../../../mvl/src/mvl_objb.c \
		../../../mvl/src/mvl_send.c \
		../../../mvl/src/mvl_serv.c \
		../../../mvl/src/mvl_typ2.c \
		../../../mvl/src/mvl_type.c \
		../../../mvl/src/mvl_var.c \
		../../../mvl/src/s_cancel.c \
		../../../mvl/src/s_concl.c \
		../../../mvl/src/s_defvl.c \
		../../../mvl/src/s_delvl.c \
		../../../mvl/src/s_fclose.c \
		../../../mvl/src/s_fdel.c \
		../../../mvl/src/s_fdir.c \
		../../../mvl/src/s_fopen.c \
		../../../mvl/src/s_fread.c \
		../../../mvl/src/s_fren.c \
		../../../mvl/src/s_getcl.c \
		../../../mvl/src/s_getdom.c \
		../../../mvl/src/s_getnam.c \
		../../../mvl/src/s_getvaa.c \
		../../../mvl/src/s_getvla.c \
		../../../mvl/src/s_ident.c \
		../../../mvl/src/s_info.c \
		../../../mvl/src/s_jinit.c \
		../../../mvl/src/s_jread.c \
		../../../mvl/src/s_jstat.c \
		../../../mvl/src/s_obtfi.c \
		../../../mvl/src/s_read.c \
		../../../mvl/src/s_status.c \
		../../../mvl/src/s_ustat.c \
		../../../mvl/src/s_write.c \

		
			
INCLUDEPATH +=	\
			 ../../../inc	\


                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                