// xlsxglobal.h

#ifndef XLSXGLOBAL_H
#define XLSXGLOBAL_H

// 该兼容层面向 VS2013 及更早的旧编译器：当时 MSVC STL 没有 stdext 命名空间，
// 需要把 stdext 映射到 std。VS2015+ 的 STL 自带 stdext 命名空间，
// 若仍做此宏替换会导致标准库头（<iterator>/<xhash>）解析失败。
#if defined(_MSC_VER) && _MSC_VER < 1900
#  ifndef stdext
#    define stdext ::std
#  endif
#  include <iterator>
namespace std {
    template<class _Iter>
    inline _Iter make_checked_array_iterator(_Iter _Array, size_t _Size, size_t _Start = 0) {
        return _Array + _Start;
    }
}
#endif

#include <cstdio>
#include <iostream>
#include <string>

#include <QByteArray>
#include <QIODevice>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariant>

#if defined(QXlsx_SHAREDLIB)
#    if defined(QXlsx_EXPORTS)
#        define QXLSX_EXPORT Q_DECL_EXPORT
#    else
#        define QXLSX_EXPORT Q_DECL_IMPORT
#    endif
#else
#    define QXLSX_EXPORT
#endif

#define QT_BEGIN_NAMESPACE_XLSX namespace QXlsx {
#define QT_END_NAMESPACE_XLSX }

#define QXLSX_USE_NAMESPACE using namespace QXlsx;

#endif // XLSXGLOBAL_H
