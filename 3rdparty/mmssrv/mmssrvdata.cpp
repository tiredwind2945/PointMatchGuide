#if _MSC_VER >= 1600
#pragma execution_character_set("utf-8")
#endif

#include "mmssrvdata.h"
#include <stdio.h>

IMP_INSTANCE(MmsSrvData,0)

MmsSrvData::MmsSrvData(QObject *parent) :
    QObject(parent)
{
    m_currentID=1;
    startTimer(10000);
}

FILE* MmsSrvData::GetFile(int id)
{
    for(int i=0;i<m_lstFile.count();i++){
        FileStruct& fs=m_lstFile[i];
        if(fs.id==id){
            return fs.fp;
        }
    }
    return 0;
}

int MmsSrvData::UpdateFile(FILE *fp)
{
    for(int i=0;i<m_lstFile.count();i++){
        FileStruct& fs=m_lstFile[i];
        if(fs.fp==fp){
            fs.time.start();
            return fs.id;
        }
    }
    FileStruct fs;
    fs.fp=fp;
    fs.id=m_currentID++;
    fs.time.start();
    m_lstFile.append(fs);
    return fs.id;
}

void MmsSrvData::RemoveFile(FILE *fp)
{
    for(int i=0;i<m_lstFile.count();i++){
        FileStruct& fs=m_lstFile[i];
        if(fs.fp==fp){
            m_lstFile.removeAt(i);
            break;
        }
    }
}

void MmsSrvData::timerEvent(QTimerEvent *)
{
    int i=0;
    while(i<m_lstFile.count()){
        FileStruct& fs=m_lstFile[i];
        if( fs.time.elapsed()>600*1000) {
            fclose(fs.fp);
            m_lstFile.removeAt(i);
            continue;
        }
        i++;
    }
}
