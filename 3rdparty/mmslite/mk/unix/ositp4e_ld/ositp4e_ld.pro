include( $(MMS_ROOT)/lib/staticlib.pri )
TARGET=ositp4e_ld

DEFINES	+= \
		MMS_LITE \
		LEAN_T \
		MOSI \
		TP4_ENABLED \
		DEBUG_SISCO
		
			
SOURCES += 	../../../uca/acse/audt_dec.c \
			../../../uca/acse/audt_enc.c \
			../../../uca/leant/clnp_dec.c \
			../../../uca/leant/clnp_enc.c \
			../../../uca/leant/clnp_esh.c \
			../../../uca/leant/clnp_eth.c \
			../../../uca/leant/clnp_hc.c \
			../../../uca/leant/clnp_llc.c \
			../../../uca/leant/clnp_sta.c \
			../../../uca/leant/clnp_thr.c \
			../../../uca/leant/clnp_usr.c \
			../../../uca/leant/clnp_unx.c \
			../../../uca/leant/ethertyp.c \
#			../../../uca/leant/clnp_win32.c \
#			../../../uca/leant/ethsub.c 

					
INCLUDEPATH +=	\
			 ../../../inc	\
			 	