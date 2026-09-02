#pragma once

// 产品层只通过 PowerCommCore 公共门面使用通信能力；这些别名用于平滑迁移
// 既有控制器和对话框，避免在 UI 中传播第三方协议类型。
#include <powercomm/iec104/iec104client.h>
#include <powercomm/iec104/iec104server.h>
#include <powercomm/iec61850/iec61850client.h>
#include <powercomm/iec61850/iec61850server.h>

using Iec104Client = PowerComm::Iec104::Iec104Client;
using Iec104Server = PowerComm::Iec104::Iec104Server;
using Iec61850Client = PowerComm::Iec61850::Iec61850Client;
using Iec61850ReportItem = PowerComm::Iec61850::ReportItem;
using Iec61850ReportMetadata = PowerComm::Iec61850::ReportMetadata;
using Ported61850Server = PowerComm::Iec61850::Iec61850Server;
