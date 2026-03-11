#ifndef FILE_HELPER_H
#define FILE_HELPER_H

#include <QDir>
#include <QTextStream>
#include <QStringList>
#include <QFileInfoList>

namespace WISCOM
{
    namespace FILE
    {
        static const QStringList getFilesByFormat(const QString &folderpath, const QString &format) // example: "*.txt"
        {
            QStringList ls_filepath;

            QDir folder(folderpath);
            if(folder.exists())
            {
                QFileInfoList files = folder.entryInfoList(QStringList() << format, QDir::Files);
                foreach(QFileInfo file, files)
                    ls_filepath.append(file.filePath());
            }
            return ls_filepath;
        }
    }

    namespace STRING {
    }
}

#endif // FILE_HELPER_H