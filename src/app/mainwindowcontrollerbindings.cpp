#include "app/mainwindowcontrollerbindings.h"

#include "ui_mainwindow.h"
#include "simulation/ui/simu104controller.h"
#include "simulation/ui/simu61850controller.h"
#include "ui/controllers/importcontroller.h"
#include "ui/controllers/validationcontroller.h"
#include "ui/controllers/networkconfigcontroller.h"
#include "ui/controllers/channelconfigcontroller.h"
#include "ui/controllers/reportpagecontroller.h"
#include "pointmatch/stationremotecheck/ui/stationremotecheckcontroller.h"
#include "pointmatch/stationremotecheck/ui/backendverifycontroller.h"
#include "pointmatch/common/ui/pointmatchstatus.h"
#include "pointmatch/masterstationpointmatch/ui/masterstationpointmatchcontroller.h"
#include "pointmatch/sequenceforwarding/ui/sequenceforwardingcontroller.h"

namespace MainWindowControllerBindings {

Simu104View simu104(Ui::MainWindow &ui)
{
    Simu104View view;
    view.btn_simu104_connect = ui.btn_simu104_connect;
    view.btn_simu104_disconnect = ui.btn_simu104_disconnect;
    view.btn_simu104_gi = ui.btn_simu104_gi;
    view.btn_simu104_query = ui.btn_simu104_query;
    view.btn_simu104_reconnect = ui.btn_simu104_reconnect;
    view.btn_simu104_refresh = ui.btn_simu104_refresh;
    view.btn_simu104_reset = ui.btn_simu104_reset;
    view.btn_simu104_testframe = ui.btn_simu104_testframe;
    view.btn_simu104_timesync = ui.btn_simu104_timesync;
    view.btn_simu104_yk_cancel = ui.btn_simu104_yk_cancel;
    view.btn_simu104_yk_exec = ui.btn_simu104_yk_exec;
    view.btn_simu104_yk_preset = ui.btn_simu104_yk_preset;
    view.btn_simu104_yt_cancel = ui.btn_simu104_yt_cancel;
    view.btn_simu104_yt_exec = ui.btn_simu104_yt_exec;
    view.btn_simu104_yt_preset = ui.btn_simu104_yt_preset;
    view.chk_simu104_yk_offset = ui.chk_simu104_yk_offset;
    view.chk_simu104_yt_offset = ui.chk_simu104_yt_offset;
    view.cmb_simu104_ied = ui.cmb_simu104_ied;
    view.cmb_simu104_type = ui.cmb_simu104_type;
    view.cmb_simu104_yk_ioa = ui.cmb_simu104_yk_ioa;
    view.cmb_simu104_yt_ioa = ui.cmb_simu104_yt_ioa;
    view.lbl_simu104_connstatus = ui.lbl_simu104_connstatus;
    view.lbl_simu104_ip = ui.lbl_simu104_ip;
    view.lbl_simu104_online = ui.lbl_simu104_online;
    view.lbl_simu104_remoteip = ui.lbl_simu104_remoteip;
    view.lbl_simu104_txrx = ui.lbl_simu104_txrx;
    view.le_simu104_search = ui.le_simu104_search;
    view.lsw_simu104_events = ui.lsw_simu104_events;
    view.lsw_simu104_frames = ui.lsw_simu104_frames;
    view.rdo_simu104_control_close = ui.rdo_simu104_control_close;
    view.sp_simu104_bottom = ui.sp_simu104_bottom;
    view.spb_simu104_control_val = ui.spb_simu104_control_val;
    view.tbv_simu104 = ui.tbv_simu104;
    return view;
}

Simu61850View simu61850(Ui::MainWindow &ui)
{
    Simu61850View view;
    view.start = ui.btn_61850_start;
    view.stop = ui.btn_61850_stop;
    view.query = ui.btn_61850_query;
    view.refresh = ui.btn_61850_refresh;
    view.resetAll = ui.btn_61850_reset_all;
    view.resetYx = ui.btn_61850_reset_yx;
    view.sendAll = ui.btn_61850_send_all;
    view.autoStart = ui.btn_61850_auto_start;
    view.autoStop = ui.btn_61850_auto_stop;
    view.iedFilter = ui.cmb_61850_ied;
    view.typeFilter = ui.cmb_61850_type;
    view.fcFilter = ui.cmb_61850_fc;
    view.stats = ui.lbl_61850_stats;
    view.status = ui.lbl_61850_status;
    view.localIp = ui.lbl_simu61850_ip;
    view.iedSearch = ui.le_61850_ied_search;
    view.search = ui.le_61850_search;
    view.period = ui.le_61850_period;
    view.step = ui.le_61850_step;
    view.minimum = ui.le_61850_min;
    view.maximum = ui.le_61850_max;
    view.events = ui.lw_61850_events;
    view.frames = ui.lw_61850_frames;
    view.periodic = ui.rb_61850_periodic;
    view.random = ui.rb_61850_random;
    view.sine = ui.rb_61850_sine;
    view.mainSplitter = ui.spl_61850_main;
    view.bottomSplitter = ui.spl_61850_bottom;
    view.points = ui.tbv_61850;
    view.iedTree = ui.tv_61850_ied;
    view.clientSessions = ui.tbw_61850_clients;
    return view;
}

ImportView importPage(Ui::MainWindow &ui)
{
    return {ui.page_data_import};
}

ValidationView validation(Ui::MainWindow &ui)
{
    ValidationView view;
    view.btn_dataverify = ui.btn_dataverify;
    view.btn_export_coherence = ui.btn_export_coherence;
    view.btn_export_file = ui.btn_export_file;
    view.btn_file_diff = ui.btn_file_diff;
    view.btn_mapping_manage = ui.btn_mapping_manage;
    view.btn_verify_coherence = ui.btn_verify_coherence;
    view.btn_vertify_file = ui.btn_vertify_file;
    view.chk_fv_cime = ui.chk_fv_cime;
    view.chk_fv_pointtable = ui.chk_fv_pointtable;
    view.chk_fv_rcd = ui.chk_fv_rcd;
    view.chk_fv_scd = ui.chk_fv_scd;
    view.cmb_filter_type = ui.cmb_filter_type;
    view.lbl_ci_breakdown = ui.lbl_ci_breakdown;
    view.lbl_ci_fail = ui.lbl_ci_fail;
    view.lbl_ci_manual = ui.lbl_ci_manual;
    view.lbl_ci_pass = ui.lbl_ci_pass;
    view.lbl_ci_rate = ui.lbl_ci_rate;
    view.lbl_ci_rate_types = ui.lbl_ci_rate_types;
    view.lbl_ci_synthetic = ui.lbl_ci_synthetic;
    view.lbl_ci_total = ui.lbl_ci_total;
    view.lbl_ci_yc = ui.lbl_ci_yc;
    view.lbl_ci_yx = ui.lbl_ci_yx;
    view.lbl_fv_cime_path = ui.lbl_fv_cime_path;
    view.lbl_fv_err = ui.lbl_fv_err;
    view.lbl_fv_info = ui.lbl_fv_info;
    view.lbl_fv_point_path = ui.lbl_fv_point_path;
    view.lbl_fv_rcd_path = ui.lbl_fv_rcd_path;
    view.lbl_fv_scd_path = ui.lbl_fv_scd_path;
    view.lbl_fv_warn = ui.lbl_fv_warn;
    view.lbl_ov_check_time = ui.lbl_ov_check_time;
    view.lbl_ov_cime_result = ui.lbl_ov_cime_result;
    view.lbl_ov_cime_status = ui.lbl_ov_cime_status;
    view.lbl_ov_create_time = ui.lbl_ov_create_time;
    view.lbl_ov_file_err = ui.lbl_ov_file_err;
    view.lbl_ov_file_warn = ui.lbl_ov_file_warn;
    view.lbl_ov_gate_result = ui.lbl_ov_gate_result;
    view.lbl_ov_import_time = ui.lbl_ov_import_time;
    view.lbl_ov_manual = ui.lbl_ov_manual;
    view.lbl_ov_manufacturer = ui.lbl_ov_manufacturer;
    view.lbl_ov_matched = ui.lbl_ov_matched;
    view.lbl_ov_name_diff = ui.lbl_ov_name_diff;
    view.lbl_ov_name_similar = ui.lbl_ov_name_similar;
    view.lbl_ov_name_suspect = ui.lbl_ov_name_suspect;
    view.lbl_ov_point_result = ui.lbl_ov_point_result;
    view.lbl_ov_point_status = ui.lbl_ov_point_status;
    view.lbl_ov_project_name = ui.lbl_ov_project_name;
    view.lbl_ov_rcd_result = ui.lbl_ov_rcd_result;
    view.lbl_ov_rcd_status = ui.lbl_ov_rcd_status;
    view.lbl_ov_rcd_ver = ui.lbl_ov_rcd_ver;
    view.lbl_ov_scd_result = ui.lbl_ov_scd_result;
    view.lbl_ov_scd_status = ui.lbl_ov_scd_status;
    view.lbl_ov_scd_ver = ui.lbl_ov_scd_ver;
    view.lbl_ov_station_name = ui.lbl_ov_station_name;
    view.lbl_ov_synthetic = ui.lbl_ov_synthetic;
    view.lbl_ov_total_points = ui.lbl_ov_total_points;
    view.lbl_ov_unmatched = ui.lbl_ov_unmatched;
    view.lbl_ov_voltage = ui.lbl_ov_voltage;
    view.le_filter_coherence = ui.le_filter_coherence;
    view.le_filter_file = ui.le_filter_file;
    view.rdo_all_page2 = ui.rdo_all_page2;
    view.rdo_yc_page2 = ui.rdo_yc_page2;
    view.rdo_yx_page2 = ui.rdo_yx_page2;
    view.tbw_dataverify = ui.tbw_dataverify;
    view.tbw_fv_problems = ui.tbw_fv_problems;
    return view;
}

NetworkConfigView networkConfig(Ui::MainWindow &ui)
{
    NetworkConfigView view;
    view.channelAddresses = {ui.le_104_remote_ip, ui.le_104_remote_ip_2, ui.le_104_remote_ip_3, ui.le_104_remote_ip_4};
    view.btn_netconfig_104 = ui.btn_netconfig_104;
    view.lbl_connstatus_104 = ui.lbl_connstatus_104;
    view.lbl_connstatus_61850 = ui.lbl_connstatus_61850;
    view.lbl_networkoperation_61850 = ui.lbl_networkoperation_61850;
    view.le_104_asdu = ui.le_104_asdu;
    view.le_104_remote_ip = ui.le_104_remote_ip;
    view.le_104_remote_port = ui.le_104_remote_port;
    view.le_104_timeout = ui.le_104_timeout;
    view.w_61850_network_config = ui.w_61850_network_config;
    view.w_61850_receiver_config = ui.w_61850_receiver_config;
    return view;
}

ChannelConfigView channelConfig(Ui::MainWindow &ui)
{
    ChannelConfigView view;
    view.channelAddresses = {ui.le_104_remote_ip, ui.le_104_remote_ip_2, ui.le_104_remote_ip_3, ui.le_104_remote_ip_4};
    view.channelEnabled = {ui.chk_104_channel_1, ui.chk_104_channel_2, ui.chk_104_channel_3, ui.chk_104_channel_4};
    view.cmb_104_active_channel = ui.cmb_104_active_channel;
    view.w_61850_timesync_host = ui.w_61850_timesync_host;
    view.protocolSettingsControl = ui.btn_netconfig_advanced;
    view.btn_104_protocol_parameters = ui.btn_104_protocol_parameters;
    view.lbl_104_protocol_title = ui.lbl_104_protocol_title;
    view.lbl_104_protocol_arrow = ui.lbl_104_protocol_arrow;
    view.w_104_protocol_parameters = ui.w_104_protocol_parameters;
    view.cmb_104_sco_format = ui.cmb_104_sco_format;
    view.le_104_asdu = ui.le_104_asdu;
    view.le_104_remote_ip = ui.le_104_remote_ip;
    view.le_104_remote_port = ui.le_104_remote_port;
    view.le_104_timeout = ui.le_104_timeout;
    view.w_61850_network_config = ui.w_61850_network_config;
    view.w_61850_receiver_config = ui.w_61850_receiver_config;
    return view;
}

PointMatchStatusView pointMatchStatus(Ui::MainWindow &ui)
{
    PointMatchStatusView view;
    view.container = ui.frm_pointmatch_status;
    view.level = ui.lbl_pointmatch_status_level;
    view.source = ui.lbl_pointmatch_status_source;
    view.summary = ui.lbl_pointmatch_status_summary;
    view.detail = ui.lbl_pointmatch_status_detail;
    view.time = ui.lbl_pointmatch_status_time;
    return view;
}

StationRemoteCheckView stationRemoteCheck(Ui::MainWindow &ui)
{
    StationRemoteCheckView view;
    view.btn_station_check_config = ui.btn_station_check_config;
    view.btn_station_check_export = ui.btn_station_check_export;
    view.btn_station_check_pause = ui.btn_station_check_pause;
    view.btn_station_check_start = ui.btn_station_check_start;
    view.btn_station_check_stop = ui.btn_station_check_stop;
    view.chk_station_check_advanced = ui.chk_station_check_advanced;
    view.cmb_station_check_scope = ui.cmb_station_check_scope;
    view.cmb_station_check_type = ui.cmb_station_check_type;
    view.lbl_header_104 = ui.lbl_header_104;
    view.lbl_header_61850 = ui.lbl_header_61850;
    view.operationStatus = pointMatchStatus(ui);
    view.lbl_station_check_current = ui.lbl_station_check_current;
    view.lbl_station_check_summary = ui.lbl_station_check_summary;
    view.prg_station_check_progress = ui.prg_station_check_progress;
    view.spb_station_check_testvalue = ui.spb_station_check_testvalue;
    view.tbw_station_check_result = ui.tbw_station_check_result;
    return view;
}

MasterStationPointMatchView masterStationPointMatch(Ui::MainWindow &ui)
{
    MasterStationPointMatchView view;
    view.btn_master_station_clear = ui.btn_master_station_clear;
    view.btn_master_station_pause = ui.btn_master_station_pause;
    view.btn_master_station_start = ui.btn_master_station_start;
    view.btn_master_station_stop = ui.btn_master_station_stop;
    view.cmb_master_station_status = ui.cmb_master_station_status;
    view.cmb_master_station_type = ui.cmb_master_station_type;
    view.lbl_master_station_104status = ui.lbl_master_station_104status;
    view.lbl_master_station_61850status = ui.lbl_master_station_61850status;
    view.lbl_master_station_runstatus = ui.lbl_master_station_runstatus;
    view.lbl_master_station_summary = ui.lbl_master_station_summary;
    view.operationStatus = pointMatchStatus(ui);
    view.tbw_master_station_result = ui.tbw_master_station_result;
    return view;
}

SequenceForwardingView sequenceForwarding(Ui::MainWindow &ui)
{
    SequenceForwardingView view;
    view.btn_sequence_forwarding_manual_session = ui.btn_sequence_forwarding_manual_session;
    view.btn_sequence_forwarding_yc_pause = ui.btn_sequence_forwarding_yc_pause;
    view.btn_sequence_forwarding_yc_start = ui.btn_sequence_forwarding_yc_start;
    view.btn_sequence_forwarding_yc_stop = ui.btn_sequence_forwarding_yc_stop;
    view.btn_sequence_forwarding_yx_pause = ui.btn_sequence_forwarding_yx_pause;
    view.btn_sequence_forwarding_yx_start = ui.btn_sequence_forwarding_yx_start;
    view.btn_sequence_forwarding_yx_stop = ui.btn_sequence_forwarding_yx_stop;
    view.chk_sequence_forwarding_yc_failures_only = ui.chk_sequence_forwarding_yc_failures_only;
    view.chk_sequence_forwarding_yx_failures_only = ui.chk_sequence_forwarding_yx_failures_only;
    view.dsb_sequence_forwarding_yc_offset = ui.dsb_sequence_forwarding_yc_offset;
    view.lbl_sequence_forwarding_interval = ui.lbl_sequence_forwarding_interval;
    view.lbl_sequence_forwarding_retry = ui.lbl_sequence_forwarding_retry;
    view.operationStatus = pointMatchStatus(ui);
    view.lbl_sequence_forwarding_yc_executable = ui.lbl_sequence_forwarding_yc_executable;
    view.lbl_sequence_forwarding_yc_failed = ui.lbl_sequence_forwarding_yc_failed;
    view.lbl_sequence_forwarding_yc_interval = ui.lbl_sequence_forwarding_yc_interval;
    view.lbl_sequence_forwarding_yc_offset = ui.lbl_sequence_forwarding_yc_offset;
    view.lbl_sequence_forwarding_yc_retry = ui.lbl_sequence_forwarding_yc_retry;
    view.lbl_sequence_forwarding_yc_succeeded = ui.lbl_sequence_forwarding_yc_succeeded;
    view.lbl_sequence_forwarding_yc_total = ui.lbl_sequence_forwarding_yc_total;
    view.lbl_sequence_forwarding_yc_unmapped = ui.lbl_sequence_forwarding_yc_unmapped;
    view.lbl_sequence_forwarding_yx_executable = ui.lbl_sequence_forwarding_yx_executable;
    view.lbl_sequence_forwarding_yx_failed = ui.lbl_sequence_forwarding_yx_failed;
    view.lbl_sequence_forwarding_yx_rule = ui.lbl_sequence_forwarding_yx_rule;
    view.lbl_sequence_forwarding_yx_succeeded = ui.lbl_sequence_forwarding_yx_succeeded;
    view.lbl_sequence_forwarding_yx_total = ui.lbl_sequence_forwarding_yx_total;
    view.lbl_sequence_forwarding_yx_unmapped = ui.lbl_sequence_forwarding_yx_unmapped;
    view.rdo_sequence_forwarding_automatic = ui.rdo_sequence_forwarding_automatic;
    view.rdo_sequence_forwarding_manual = ui.rdo_sequence_forwarding_manual;
    view.spb_sequence_forwarding_interval = ui.spb_sequence_forwarding_interval;
    view.spb_sequence_forwarding_retry = ui.spb_sequence_forwarding_retry;
    view.spb_sequence_forwarding_yc_interval = ui.spb_sequence_forwarding_yc_interval;
    view.spb_sequence_forwarding_yc_retry = ui.spb_sequence_forwarding_yc_retry;
    view.tbw_sequence_forwarding_yc = ui.tbw_sequence_forwarding_yc;
    view.tbw_sequence_forwarding_yx = ui.tbw_sequence_forwarding_yx;
    return view;
}

BackendVerifyView backendVerify(Ui::MainWindow &ui)
{
    BackendVerifyView view;
    view.btn_bv_export = ui.btn_bv_export;
    view.btn_bv_import = ui.btn_bv_import;
    view.btn_bv_verify = ui.btn_bv_verify;
    view.lbl_bv_filestatus = ui.lbl_bv_filestatus;
    view.lbl_bv_summary = ui.lbl_bv_summary;
    view.spb_bv_threshold = ui.spb_bv_threshold;
    view.spb_bv_window = ui.spb_bv_window;
    view.tbw_bv_events = ui.tbw_bv_events;
    view.tbw_bv_master_events = ui.tbw_bv_master_events;
    view.tbw_bv_results = ui.tbw_bv_results;
    return view;
}

ReportPageView reportPage(Ui::MainWindow &ui)
{
    ReportPageView view;
    view.btn_rpt_export_excel = ui.btn_rpt_export_excel;
    view.btn_rpt_export_pdf = ui.btn_rpt_export_pdf;
    view.btn_rpt_refresh = ui.btn_rpt_refresh;
    view.cmb_rpt_sequence_run = ui.cmb_rpt_sequence_run;
    view.cmb_rpt_status = ui.cmb_rpt_status;
    view.cmb_rpt_type = ui.cmb_rpt_type;
    view.grp_rpt_backend = ui.grp_rpt_backend;
    view.grp_rpt_fail = ui.grp_rpt_fail;
    view.grp_rpt_pass = ui.grp_rpt_pass;
    view.grp_rpt_rate = ui.grp_rpt_rate;
    view.grp_rpt_total = ui.grp_rpt_total;
    view.lbl_rpt_backend = ui.lbl_rpt_backend;
    view.lbl_rpt_backend_title = ui.lbl_rpt_backend_title;
    view.lbl_rpt_detail_title = ui.lbl_rpt_detail_title;
    view.lbl_rpt_fail = ui.lbl_rpt_fail;
    view.lbl_rpt_info = ui.lbl_rpt_info;
    view.lbl_rpt_pass = ui.lbl_rpt_pass;
    view.lbl_rpt_rate = ui.lbl_rpt_rate;
    view.lbl_rpt_sequence_run = ui.lbl_rpt_sequence_run;
    view.lbl_rpt_summary = ui.lbl_rpt_summary;
    view.lbl_rpt_title = ui.lbl_rpt_title;
    view.lbl_rpt_total = ui.lbl_rpt_total;
    view.lbl_rpt_typestat_title = ui.lbl_rpt_typestat_title;
    view.le_rpt_filter = ui.le_rpt_filter;
    view.spb_bv_threshold = ui.spb_bv_threshold;
    view.spb_bv_window = ui.spb_bv_window;
    view.tbw_rpt_backend = ui.tbw_rpt_backend;
    view.tbw_rpt_detail = ui.tbw_rpt_detail;
    view.tbw_rpt_typestat = ui.tbw_rpt_typestat;
    view.w_rpt_right = ui.w_rpt_right;
    return view;
}

} // namespace MainWindowControllerBindings
