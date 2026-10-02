# 产品侧共享报告数据类型与通用文件输出。
# 对点模式专属的报告构建与顺序转发导出归属 pointmatch 模块（见 pointmatch.cmake）。
target_sources(pointmatchguide PRIVATE
    report/tablereportwriter.h
    report/tablereportwriter.cpp

    report/reportexcelwriter.cpp
    report/reportexcelwriter.h

    report/reporttypes.h
    report/reportintegrity.cpp
    report/reportintegrity.h
    report/reportpdfwriter.cpp
    report/reportpdfwriter.h
    report/excelreportwriter.cpp
    report/excelreportwriter.h
)
