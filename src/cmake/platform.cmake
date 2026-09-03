# 网络执行、提权通信与时间同步等平台适配。
target_sources(pointmatchguide PRIVATE
    platform/timesync/iec61850timesyncservice.cpp
    platform/timesync/iec61850timesyncservice.h
    platform/timesync/continuoussntprunner.cpp
    platform/timesync/continuoussntprunner.h
    platform/privilege/privilegedsockettransfer.cpp
    platform/privilege/privilegedsockettransfer.h
    platform/privilege/privilegedprocesslauncher.cpp
    platform/privilege/privilegedprocesslauncher.h
    platform/network/common/iec61850clientreadinesspolicy.cpp
    platform/network/common/iec61850clientreadinesspolicy.h
    platform/network/common/iec61850dualnetworkpolicy.cpp
    platform/network/common/iec61850dualnetworkpolicy.h
    platform/network/common/iec61850networkhealth.cpp
    platform/network/common/iec61850networkhealth.h
    platform/network/common/iec61850networkrequestbuilder.cpp
    platform/network/common/iec61850networkrequestbuilder.h
    platform/network/common/iec61850networktypes.h
    platform/network/common/iec61850networkvalidation.cpp
    platform/network/common/iec61850networkvalidation.h
    platform/network/common/iec61850receiverconfig.cpp
    platform/network/common/iec61850receiverconfig.h
    platform/network/common/iec61850timesyncconfig.cpp
    platform/network/common/iec61850timesyncconfig.h
    platform/network/common/managednetworktransaction.cpp
    platform/network/common/managednetworktransaction.h
    platform/network/common/networkconfigurationexecutor.cpp
    platform/network/common/networkconfigurationexecutor.h
    platform/network/common/networkinterfacequery.cpp
    platform/network/common/networkinterfacequery.h
    platform/network/common/receivernetworkplan.cpp
    platform/network/common/receivernetworkplan.h
    platform/network/linux/linuxdirectlinkrouteexecutor.cpp
    platform/network/linux/linuxdirectlinkrouteexecutor.h
    platform/network/linux/linuxdirectlinkroutepolicy.cpp
    platform/network/linux/linuxdirectlinkroutepolicy.h
    platform/network/linux/linuxdirectlinkroutetransaction.cpp
    platform/network/linux/linuxdirectlinkroutetransaction.h
    platform/network/linux/linuxnetworkresourcecodec.cpp
    platform/network/linux/linuxnetworkresourcecodec.h
    platform/network/linux/linuxreceivernetworkexecutor.cpp
    platform/network/linux/linuxreceivernetworkexecutor.h
    platform/network/windows/windowsnetworkbroker.cpp
    platform/network/windows/windowsnetworkbroker.h
    platform/network/windows/windowsnetworkresourcepolicy.cpp
    platform/network/windows/windowsnetworkresourcepolicy.h
    platform/network/windows/windowsnetworkrows.cpp
    platform/network/windows/windowsnetworkrows.h
    platform/network/windows/windowsnetworkstate.cpp
    platform/network/windows/windowsnetworkstate.h
    platform/network/windows/windowsreceivernetworkexecutor.cpp
    platform/network/windows/windowsreceivernetworkexecutor.h
)

# 查询和静态配置执行器提供同一公共接口，每个平台只编译自己的实现。
if(WIN32)
    target_sources(pointmatchguide PRIVATE
        platform/network/windows/windowsnetworkconfigurationexecutor.cpp
        platform/network/windows/windowsnetworkinterfacequery.cpp
    )
else()
    target_sources(pointmatchguide PRIVATE
        platform/network/linux/linuxnetworkconfigurationexecutor.cpp
        platform/network/linux/linuxnetworkinterfacequery.cpp
    )
endif()
