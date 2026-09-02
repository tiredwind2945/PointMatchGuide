#include "filetransferfactory.h"
#include "iec104filetransferclient.h"
#include "iec61850filetransferclient.h"

namespace FileTransfer {

IFileTransferClient *createClient(Protocol protocol, QObject *parent)
{
    switch (protocol) {
    case Protocol::Iec104:
        return new Iec104FileTransferClient(parent);
    case Protocol::Iec61850:
        return new Iec61850FileTransferClient(parent);
    }
    return nullptr;
}

} // namespace FileTransfer
