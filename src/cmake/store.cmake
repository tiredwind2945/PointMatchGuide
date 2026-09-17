# 通用持久化门面、元数据、配置与点数据访问。
target_sources(pointmatchguide PRIVATE
    store/facade/dbmanager.cpp
    store/facade/dbmanager.h
    store/metadata/configstore.cpp
    store/metadata/configstore.h
    store/metadata/metadatatypes.h
    store/metadata/passwordsecurity.cpp
    store/metadata/passwordsecurity.h
    store/metadata/projectstore.cpp
    store/metadata/projectstore.h
    store/configuration/channelconfigstore.cpp
    store/configuration/channelconfigstore.h
    store/configuration/configurationtypes.h
    store/configuration/pointmatchconfigstore.cpp
    store/configuration/pointmatchconfigstore.h
    store/configuration/pointtableimportconfigstore.cpp
    store/configuration/pointtableimportconfigstore.h
    store/pointdata/iedstore.cpp
    store/pointdata/iedstore.h
    store/pointdata/pointdatarecords.h
    store/pointdata/mappingstore.cpp
    store/pointdata/mappingstore.h
    store/pointdata/pointtablestore.cpp
    store/pointdata/pointtablestore.h
)
