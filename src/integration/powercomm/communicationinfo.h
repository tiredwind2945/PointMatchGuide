#pragma once

// SCL Communication 值对象由 PowerCommCore 统一维护，产品解析器直接复用。
#include <powercomm/data/model/communicationinfo.h>

// 产品代码仍使用原有短类型名；实际定义由 PowerCommCore 统一维护。
using AddressInfo = PowerComm::Data::AddressInfo;
using GseInfo = PowerComm::Data::GseInfo;
using ConnectedAPInfo = PowerComm::Data::ConnectedAPInfo;
using SubNetworkInfo = PowerComm::Data::SubNetworkInfo;
using CommunicationInfo = PowerComm::Data::CommunicationInfo;
