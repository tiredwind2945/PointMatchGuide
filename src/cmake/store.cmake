# 通用持久化门面、元数据、配置与点数据访问。
target_sources(pointmatchguide PRIVATE
    store/metadata/accountrepository.cpp
    store/metadata/accountrepository.h
    store/facade/projectsessionrepository.cpp
    store/facade/projectsessionrepository.h
    store/metadata/recentprojectrepository.cpp
    store/metadata/recentprojectrepository.h

    store/metadata/reportauditstore.cpp
    store/metadata/reportauditstore.h

    store/configuration/channelconfigrepository.cpp
    store/configuration/channelconfigrepository.h
    store/facade/dbmanager.cpp
    store/facade/dbmanager.h
    store/metadata/configstore.cpp
    store/metadata/configstore.h
    store/metadata/metadatatypes.h
    store/metadata/passwordsecurity.cpp
    store/metadata/passwordsecurity.h
    store/metadata/projectoverviewreader.h
    store/metadata/projectoverviewreader.cpp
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

target_sources(pointmatchguide PRIVATE store/metadata/projectdatabase.h store/metadata/projectdatabase.cpp)
