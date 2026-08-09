#include <qdebug.h>
#include <qdatetime.h>
#include <qdatastream.h>
#define PLATFORM_ROOT                 "MMS_ROOT"
#define PLATFORM_DATETIME_FORMAT_MS   "yyyy-MM-dd hh:mm:ss"
#define PLATFORM_DIR_CONFIG "config"
#define  DEBUG_MARK_POS (qDebug()<<QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss.zzz")<<"<" << __FILE__ << "," << __LINE__ <<">:"<< __FUNCTION__)
#define  DEBUG_RAWSTR(str,p)  qDebug()<<(str)<<":"<<#p<<"="<<p
#define  RAW2QString(str)     QTextCodec::codecForName("GBK")->toUnicode(str)
#define  DEBUG_PARA1(x)   (qDebug()<< "<" << __FILE__ << "," << __LINE__ <<"."<<__FUNCTION__ <<">:\n"<<#x<<"="<<x)
#define  DEBUG_PARA2(x,y)   (qDebug()<< "<" << __FILE__ << "," << __LINE__ <<"."<<__FUNCTION__ <<">:\n"<<x<<","<<y)
#define  CHINESE_CONVERT(x) QString::fromLocal8Bit(x)
#define  epacs_debug printf
