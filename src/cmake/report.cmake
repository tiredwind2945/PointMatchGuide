# 产品侧报告数据构建与文件输出。
target_sources(pointmatchguide PRIVATE
    report/masterstationreportbuilder.cpp
    report/reportbuilder.cpp
    report/reportbuilder.h
    report/reportpdfwriter.cpp
    report/reportpdfwriter.h
    report/excelreportwriter.cpp
    report/excelreportwriter.h
)
