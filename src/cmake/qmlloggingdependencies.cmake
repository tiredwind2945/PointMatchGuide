# The Qt 6 entry uses the same public logging runtime as Widgets.
set(PMG_QML_FOUNDATION_SOURCE_DIR "${PMG_QML_POWERCOMM_SOURCE_DIR}/../foundation"
    CACHE PATH "PowerCommFoundation sources for the Qt 6 logging runtime")
if(NOT TARGET PowerComm::Logging)
    set(POWERCOMM_FOUNDATION_QT_MAJOR "6" CACHE STRING "" FORCE)
    foreach(module CRYPTO LICENSE QRTRANSFER UPDATER EQUIPMENTICONS TESTS EXAMPLES)
        set(POWERCOMM_FOUNDATION_BUILD_${module} OFF CACHE BOOL "" FORCE)
    endforeach()
    set(POWERCOMM_FOUNDATION_BUILD_LOGGING ON CACHE BOOL "" FORCE)
    add_subdirectory("${PMG_QML_FOUNDATION_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/powercommlogging" EXCLUDE_FROM_ALL)
endif()
