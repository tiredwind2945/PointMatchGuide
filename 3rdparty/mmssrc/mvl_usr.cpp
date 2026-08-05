#if _MSC_VER >= 1600
#pragma execution_character_set("utf-8")
#endif

#include "glbtypes.h"
#include "acseauth.h"
#include "mvl_defs.h"

#ifdef DEBUG_SISCO
SD_CONST static ST_CHAR *SD_CONST thisFileName = (char*)__FILE__;
#endif

MVL_TYPE_CTRL 	*mvl_type_ctrl;
ST_INT 		mvl_num_types;
MVL_VMD_CTRL 	mvl_vmd;

ST_INT m_lite_data_algn_tbl [NUM_ALGN_TYPES] = /* Data Alignment Table*/
{
        0x0000,  /* ARRSTRT_ALGN   00  */
        0x0000,  /* ARREND_ALGN    01  */
        0x0000,  /* STRSTRT_ALGN   02  */
        0x0000,  /* STREND_ALGN    03  */
        0x0000,  /* INT8_ALGN      04  */
        0x0001,  /* INT16_ALGN     05  */
        0x0003,  /* INT32_ALGN     06  */
        0x0007,  /* INT64_ALGN     07  */
        0x0003,  /* FLOAT_ALGN     08  */
        0x0007,  /* DOUBLE_ALGN    09  */
        0x0000,  /* OCT_ALGN       10  */
        0x0000,  /* BOOL_ALGN      11  */
        0x0000,  /* BCD1_ALGN      12  */
        0x0001,  /* BCD2_ALGN      13  */
        0x0003,  /* BCD4_ALGN      14  */
        0x0000,  /* BIT_ALGN       15  */
        0x0000   /* VIS_ALGN       16  */
        };

/* Init structure alignment mode variables according to 'align.cfg'	*/
ST_INT m_struct_start_algn_mode = M_STRSTART_MODE_LARGEST;	/* value of M_STRSTART_MODE from align.cfg*/
ST_INT m_struct_end_algn_mode = M_STREND_MODE_LARGEST;	/* value of M_STREND_MODE from align.cfg*/


ST_VOID u_mvl_concl_ind (MVL_COMM_EVENT *event)
{
    /* This function should do all appropriate cleanup before sending the	*/
    /* Conclude response.							*/
    mplas_concl_resp (event);	/* Send response.	*/
}
