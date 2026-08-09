#ifndef TOOLDEF_H
#define TOOLDEF_H

#define DEF_INSTANCE(cls)\
    private:\
        static cls* m_instance;\
    public:\
        static cls* GetInstance();

#define IMP_INSTANCE(cls,p)\
    cls* cls::m_instance=0;\
    cls* cls::GetInstance()\
    {\
        if(!m_instance){\
            m_instance = new cls(p);\
        }\
        return m_instance;\
    }

#define OTR(x) (QObject::tr(x.toUtf8()))
#include <qtextcodec.h>
#define UTF2STR(x) QTextCodec::codecForName("UTF-8")->toUnicode(x)
#define GBK2STR(x) QTextCodec::codecForName("GBK")->toUnicode(x)
#define CHN(x)     UTF2STR(x)
#endif // TOOLDEF_H
