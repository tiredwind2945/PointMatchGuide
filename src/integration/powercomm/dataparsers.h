#pragma once

// 产品层只通过 PowerCommCore 的公共头文件使用工程数据解析能力。
#include <powercomm/data/parser/cimeparser.h>
#include <powercomm/data/parser/historyeventparser.h>
#include <powercomm/data/parser/rcdparser.h>
#include <powercomm/data/parser/scdparser.h>
#include <powercomm/data/parser/xlsxparser.h>

using CIMEParser = PowerComm::Data::CIMEParser;
using AccessPointInfo = PowerComm::Data::AccessPointInfo;
using FesPoint = PowerComm::Data::FesPoint;
using GseControl = PowerComm::Data::GseControl;
using HistoryEvent = PowerComm::Data::HistoryEvent;
using HistoryEventIssue = PowerComm::Data::HistoryEventIssue;
using HistoryEventParser = PowerComm::Data::HistoryEventParser;
using IEDInfo = PowerComm::Data::IEDInfo;
using Point = PowerComm::Data::Point;
using PointDef = PowerComm::Data::PointDef;
using PointRow = PowerComm::Data::PointRow;
using PointRuntime = PowerComm::Data::PointRuntime;
using RcdParser = PowerComm::Data::RcdParser;
using ScdParser = PowerComm::Data::ScdParser;
using ScdValidationItem = PowerComm::Data::ScdValidationItem;
using ScdVersionInfo = PowerComm::Data::ScdVersionInfo;
using Substation = PowerComm::Data::Substation;
using SubstationInfo = PowerComm::Data::SubstationInfo;
using YCInfo = PowerComm::Data::YCInfo;
using YKInfo = PowerComm::Data::YKInfo;
using YTInfo = PowerComm::Data::YTInfo;
using YXInfo = PowerComm::Data::YXInfo;
using XlsxParser = PowerComm::Data::XlsxParser;
using XlsxPoint = PowerComm::Data::XlsxPoint;
using XlsxSheetImportInfo = PowerComm::Data::XlsxSheetImportInfo;
using XlsxPointTable = PowerComm::Data::XlsxPointTable;

inline constexpr int RCD_PARSER_ABI_VERSION =
    PowerComm::Data::RCD_PARSER_ABI_VERSION;
