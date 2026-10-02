# 四种对点模式及其共享契约、Core、Store、Report 和 UI 编排。
target_sources(pointmatchguide PRIVATE
    pointmatch/masterstationsimulation/report/preacceptancereportbuilder.h
    pointmatch/masterstationsimulation/report/preacceptancereportbuilder.cpp

    pointmatch/masterstationsimulation/store/preacceptancetypes.h
    pointmatch/masterstationsimulation/store/preacceptancestore.h
    pointmatch/masterstationsimulation/store/preacceptancestore.cpp
    pointmatch/masterstationsimulation/store/preacceptancerepository.h
    pointmatch/masterstationsimulation/store/preacceptancerepository.cpp
    pointmatch/masterstationsimulation/core/preacceptancepolicy.h
    pointmatch/masterstationsimulation/core/preacceptancepolicy.cpp

    pointmatch/report/pointmatchreportdata.cpp
    pointmatch/report/pointmatchreportreader.cpp
    pointmatch/report/pointmatchreportreader.h
    pointmatch/report/pointmatchreportexport.cpp
    pointmatch/report/pointmatchreportexport.h
    pointmatch/report/pointmatchreportmodel.cpp
    pointmatch/report/pointmatchreportmodel.h

    pointmatch/stationremotecheck/store/backendverificationrepository.h
    pointmatch/stationremotecheck/store/backendverificationrepository.cpp
    pointmatch/stationremotecheck/ui/backendverificationtask.h
    pointmatch/stationremotecheck/ui/backendverificationtask.cpp
    pointmatch/stationremotecheck/models/backendverificationmodel.h
    pointmatch/stationremotecheck/models/backendverificationmodel.cpp
    pointmatch/stationremotecheck/report/backendverificationexport.h
    pointmatch/stationremotecheck/report/backendverificationexport.cpp

    pointmatch/stationremotecheck/store/stationremotecheckrepository.h
    pointmatch/stationremotecheck/store/stationremotecheckrepository.cpp
    pointmatch/stationremotecheck/models/stationremotetablemodel.h
    pointmatch/stationremotecheck/models/stationremotetablemodel.cpp

    pointmatch/common/core/projectmode.cpp
    pointmatch/common/core/projectmode.h
    pointmatch/common/core/ptmverifier.cpp
    pointmatch/common/core/ptmverifier.h
    pointmatch/common/core/ptmtypes.h
    pointmatch/common/core/pointmatchselection.h
    pointmatch/common/core/pointmatchtransport.h
    pointmatch/common/ui/pointmatchtransportadapter.cpp
    pointmatch/common/ui/pointmatchtransportadapter.h
    pointmatch/common/ui/pointmatchstatus.cpp
    pointmatch/common/ui/pointmatchstatus.h
    pointmatch/common/ui/projectmodedialog.cpp
    pointmatch/common/ui/projectmodedialog.h
    pointmatch/common/ui/projectmodedialog.ui
    pointmatch/report/pointmatchreportbuilder.cpp
    pointmatch/report/pointmatchreportbuilder.h
    pointmatch/stationremotecheck/store/stationremotechecklegacy.cpp
    pointmatch/stationremotecheck/core/stationremotecheckdata.h
    pointmatch/stationremotecheck/core/stationremotecheckengine.cpp
    pointmatch/stationremotecheck/core/stationremotecheckengine.h
    pointmatch/stationremotecheck/core/stationremotecheckpolicy.h
    pointmatch/stationremotecheck/core/backendverifier.cpp
    pointmatch/stationremotecheck/core/backendverifier.h
    pointmatch/stationremotecheck/core/backendverificationtypes.h
    pointmatch/stationremotecheck/store/backendverificationstore.cpp
    pointmatch/stationremotecheck/store/backendverificationstore.h
    pointmatch/stationremotecheck/ui/stationremotecheckcontroller.cpp
    pointmatch/stationremotecheck/ui/stationremotecheckcontroller.h
    pointmatch/stationremotecheck/ui/backendverifycontroller.cpp
    pointmatch/stationremotecheck/ui/backendverifycontroller.h
    pointmatch/stationremotecheck/ui/pointmatchconfigdialog.cpp
    pointmatch/masterstationsimulation/ui/masterstationsimulationcontroller.cpp
    pointmatch/masterstationsimulation/ui/masterstationsimulationcontroller.h
    pointmatch/masterstationpointmatch/core/masterstationpointmatchengine.cpp
    pointmatch/masterstationpointmatch/core/masterstationpointmatchengine.h
    pointmatch/masterstationpointmatch/core/masterstationmappingpolicy.h
    pointmatch/masterstationpointmatch/core/masterstationrowfilter.h
    pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.cpp
    pointmatch/masterstationpointmatch/store/masterstationpointmatchstore.h
    pointmatch/masterstationpointmatch/report/masterstationreportbuilder.cpp
    pointmatch/masterstationpointmatch/report/masterstationreportbuilder.h
    pointmatch/masterstationpointmatch/ui/masterstationpointmatchcontroller.cpp
    pointmatch/masterstationpointmatch/ui/masterstationpointmatchcontroller.h
    pointmatch/sequenceforwarding/core/sequenceforwardingengine.cpp
    pointmatch/sequenceforwarding/core/sequenceforwardingengine.h
    pointmatch/sequenceforwarding/core/sequenceforwarding.cpp
    pointmatch/sequenceforwarding/core/sequenceforwarding.h
    pointmatch/sequenceforwarding/store/sequenceforwardingstore.cpp
    pointmatch/sequenceforwarding/store/sequenceforwardingstore.h
    pointmatch/sequenceforwarding/ui/sequenceforwardingcontroller.cpp
    pointmatch/sequenceforwarding/ui/sequenceforwardingmanualsession.cpp
    pointmatch/sequenceforwarding/ui/sequenceforwardingcontroller.h
    pointmatch/sequenceforwarding/ui/sequenceforwardingtable.cpp
    pointmatch/sequenceforwarding/ui/sequenceforwardingtable.h
    pointmatch/sequenceforwarding/report/sequenceforwardingreportexport.cpp
    pointmatch/sequenceforwarding/report/sequenceforwardingreportexport.h
    pointmatch/sequenceforwarding/report/sequenceforwardingreportbuilder.cpp
    pointmatch/sequenceforwarding/report/sequenceforwardingreportbuilder.h
)

target_sources(pointmatchguide PRIVATE pointmatch/common/models/pointmatchtablemodel.h pointmatch/common/models/pointmatchtablemodel.cpp)

target_sources(pointmatchguide PRIVATE
    pointmatch/masterstationpointmatch/store/masterstationrepository.h
    pointmatch/masterstationpointmatch/store/masterstationrepository.cpp
    pointmatch/sequenceforwarding/core/sequenceforwardingmapping.h
    pointmatch/sequenceforwarding/core/sequenceforwardingmapping.cpp
    pointmatch/sequenceforwarding/store/sequencemanualrepository.h
    pointmatch/sequenceforwarding/store/sequencemanualrepository.cpp
)
