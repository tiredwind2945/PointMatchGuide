#ifndef MMSSRV_EXPORT_H
#define MMSSRV_EXPORT_H

#include <QtGlobal>

#ifdef MMSSRV_DLL
#define MMSSRV_EXPORT Q_DECL_EXPORT
#else
#define MMSSRV_EXPORT Q_DECL_IMPORT
#endif

#endif // MMSSRV_EXPORT_H
