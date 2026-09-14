# 日志分类、异步写入与日志文件生命周期。
target_sources(pointmatchguide PRIVATE
    logging/logarchive.cpp
    logging/logarchive.h
    logging/logcategories.cpp
    logging/logconfiguration.cpp
    logging/logconfiguration.h
    logging/performancelog.cpp
    logging/performancelog.h
    logging/performancemonitor.cpp
    logging/performancemonitor.h
)
