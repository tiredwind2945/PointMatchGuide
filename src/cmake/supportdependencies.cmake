# Product support enables only byte transfer, shared resources and logging from
# PowerCommFoundation;
# it has no license/updater/crypto dependency.
set(POWERCOMM_FOUNDATION_SOURCE_DIR
    "${POWERCOMM_FRAMEWORK_SOURCE_DIR}/foundation" CACHE PATH
    "PowerCommFoundation source directory")
# 框架仓库更名前缓存的 foundation 路径在重新配置时自动切换到当前框架目录，
# 显式配置且仍然存在的自定义路径继续保留。
if(DEFINED POWERCOMM_FOUNDATION_SOURCE_DIR
        AND NOT EXISTS "${POWERCOMM_FOUNDATION_SOURCE_DIR}"
        AND EXISTS "${POWERCOMM_FRAMEWORK_SOURCE_DIR}/foundation/CMakeLists.txt")
    set(POWERCOMM_FOUNDATION_SOURCE_DIR "${POWERCOMM_FRAMEWORK_SOURCE_DIR}/foundation" CACHE PATH
        "PowerCommFoundation source directory" FORCE)
endif()
if(NOT EXISTS "${POWERCOMM_FOUNDATION_SOURCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR
        "PowerCommFoundation source not found: ${POWERCOMM_FOUNDATION_SOURCE_DIR}\n"
        "Place the complete powercommfoundation repository beside pointmatchguide, "
        "or configure with -DPOWERCOMM_FRAMEWORK_SOURCE_DIR=/path/to/powercommfoundation.")
endif()
set(POWERCOMM_FOUNDATION_BUILD_CRYPTO OFF CACHE BOOL "Unused by product support" FORCE)
set(POWERCOMM_FOUNDATION_BUILD_LICENSE OFF CACHE BOOL "Unused by product support" FORCE)
set(POWERCOMM_FOUNDATION_BUILD_UPDATER OFF CACHE BOOL "Software updater not yet implemented" FORCE)
set(POWERCOMM_FOUNDATION_BUILD_QRTRANSFER ON CACHE BOOL "Log QR transfer" FORCE)
set(POWERCOMM_FOUNDATION_BUILD_EQUIPMENTICONS ON CACHE BOOL "Shared equipment SVG resources" FORCE)
set(POWERCOMM_FOUNDATION_BUILD_LOGGING ON CACHE BOOL "Shared process logging runtime" FORCE)
set(POWERCOMM_FOUNDATION_BUILD_TESTS OFF CACHE BOOL "Tests managed by consumer" FORCE)
set(POWERCOMM_FOUNDATION_BUILD_EXAMPLES OFF CACHE BOOL "No Foundation examples" FORCE)
set(POWERCOMM_FOUNDATION_QT_MAJOR 5 CACHE STRING "Match product Qt" FORCE)
add_subdirectory("${POWERCOMM_FOUNDATION_SOURCE_DIR}"
    "${CMAKE_BINARY_DIR}/powercommfoundation" EXCLUDE_FROM_ALL)

# Explicitly consume the pinned ZXing v2.3 source, including its binary QR writer.
set(_pmg_legacy_zxing_source_dir
    "${PROJECT_SOURCE_DIR}/../../powercomm-platform/3rdparty/zxing-cpp")
set(_pmg_default_zxing_source_dir
    "${POWERCOMM_FOUNDATION_SOURCE_DIR}/3rdparty/zxing-cpp")
if(DEFINED PMG_ZXING_SOURCE_DIR
        AND PMG_ZXING_SOURCE_DIR STREQUAL _pmg_legacy_zxing_source_dir)
    set(PMG_ZXING_SOURCE_DIR "${_pmg_default_zxing_source_dir}" CACHE PATH
        "ZXing-C++ 2.3 source directory" FORCE)
else()
    set(PMG_ZXING_SOURCE_DIR "${_pmg_default_zxing_source_dir}" CACHE PATH
        "ZXing-C++ 2.3 source directory")
endif()
unset(_pmg_legacy_zxing_source_dir)
unset(_pmg_default_zxing_source_dir)
if(NOT EXISTS "${PMG_ZXING_SOURCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR
        "ZXing-C++ source not found: ${PMG_ZXING_SOURCE_DIR}\n"
        "Provide the pinned ZXing-C++ 2.3.0 source in powercommfoundation/foundation/3rdparty/zxing-cpp, "
        "or configure with -DPMG_ZXING_SOURCE_DIR=/path/to/zxing-cpp.")
endif()
set(ZXING_READERS ON CACHE BOOL "QR integration validation" FORCE)
set(ZXING_WRITERS OLD CACHE STRING "C++17 binary QR writer" FORCE)
set(ZXING_EXAMPLES OFF CACHE BOOL "No ZXing tools" FORCE)
set(ZXING_UNIT_TESTS OFF CACHE BOOL "No upstream tests" FORCE)
set(ZXING_BLACKBOX_TESTS OFF CACHE BOOL "No upstream tests" FORCE)
set(ZXING_EXPERIMENTAL_API OFF CACHE BOOL "Stable ZXing API" FORCE)
set(ZXING_DEPENDENCIES LOCAL CACHE STRING "No dependency downloads" FORCE)
add_subdirectory("${PMG_ZXING_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/zxing" EXCLUDE_FROM_ALL)
