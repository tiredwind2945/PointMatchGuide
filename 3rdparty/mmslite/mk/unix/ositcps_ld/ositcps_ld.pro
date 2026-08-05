include( $(MMS_ROOT)/lib/staticlib.pri )
TARGET=ositcps_ld

DEFINES	+=  \
            MMS_LITE \
            LEAN_T \
            MOSI \
            TP0_ENABLED \
            DEBUG_SISCO\
            GENSOCK_THREAD_SUPPORT
		
			
SOURCES += 	../../../uca/acse/acse2dec.c \
			../../../uca/acse/acse2dib.c \
			../../../uca/acse/acse2enc.c \
			../../../uca/acse/acse2var.c \
			../../../uca/leant/checksum.c \
			../../../uca/leant/copp_dec.c \
			../../../uca/leant/copp_enc.c \
			../../../uca/leant/coppdaru.c \
			../../../uca/leant/coppdcp.c \
			../../../uca/leant/coppdcpr.c \
			../../../uca/leant/cosp_dec.c \
			../../../uca/leant/cosp_enc.c \
			../../../uca/leant/cospmain.c \
			../../../src/gensock2.c \
			../../../uca/leant/lean_cfg.c \
			../../../uca/leant/lean_var.c \
			../../../uca/leant/osicfgx.c \
			../../../uca/leant/tp0_dec.c \
			../../../uca/leant/tp0_socks.c \
			../../../uca/leant/tp0calld.c \
			../../../uca/leant/tp0callg.c \
			../../../uca/leant/tp0main.c \
			../../../uca/leant/tp4_enc.c \
			../../../uca/leant/tp4port.c \
			../../../uca/leant/tpx_dec.c \
			
INCLUDEPATH +=	\
			 ../../../inc	\
			 
                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                     
