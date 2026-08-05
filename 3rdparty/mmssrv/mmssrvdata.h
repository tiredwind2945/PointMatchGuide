#ifndef MMSSRVDATA_H
#define MMSSRVDATA_H

#include <QDateTime>
#include <QObject>
#include <QMap>
#include "../tool/tooldef.h"


class MmsSrvData : public QObject
{
    Q_OBJECT
public:
    explicit MmsSrvData(QObject *parent = 0);
    int UpdateFile(FILE* fp);
    void RemoveFile(FILE* fp);
    FILE* GetFile(int id);
protected:
    void timerEvent(QTimerEvent *);
private:
    struct FileStruct{
        FILE* fp;
        int id;
        QTime time;
    };

    QList<FileStruct> m_lstFile;
    int m_currentID;
private:
    DEF_INSTANCE(MmsSrvData)
};

#endif // MMSSRVDATA_H
