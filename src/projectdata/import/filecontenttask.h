#pragma once
#include "store/pointdata/filecontentreader.h"

// Combines the committed point snapshot with formulas from its registered RCD copy.
class FileContentTask final
{
public:
    static FileContentSnapshot read(const QString &directory, int fileType);
};
