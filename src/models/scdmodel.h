#pragma once

// SCD 领域值对象由 PowerCommCore 统一维护；产品侧暂时保留原有短类型名，
// 便于逐步迁移业务代码，同时避免重复定义或不兼容的前置声明。
#include <powercomm/data/model/scdmodel.h>

using SubstationInfo = PowerComm::Data::SubstationInfo;
using AccessPointInfo = PowerComm::Data::AccessPointInfo;
using Point = PowerComm::Data::Point;
using IEDInfo = PowerComm::Data::IEDInfo;
using PointDef = PowerComm::Data::PointDef;
using PointRuntime = PowerComm::Data::PointRuntime;
using PointRow = PowerComm::Data::PointRow;
using ScdValidationItem = PowerComm::Data::ScdValidationItem;
using ScdVersionInfo = PowerComm::Data::ScdVersionInfo;
using GseControl = PowerComm::Data::GseControl;
