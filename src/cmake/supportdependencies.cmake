# Product support enables only byte transfer, shared resources and logging;
# it has no license/updater/crypto dependency.
set(POWERCOMM_PLATFORM_SOURCE_DIR "${PROJECT_SOURCE_DIR}/../../powercomm-platform" CACHE PATH
    "PowerCommPlatform source directory")
if(NOT EXISTS "${POWERCOMM_PLATFORM_SOURCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR
        "PowerCommPlatform source not found: ${POWERCOMM_PLATFORM_SOURCE_DIR}\n"
        "Place the complete powercomm-platform repository beside pointmatchguide, "
        "or configure with -DPOWERCOMM_PLATFORM_SOURCE_DIR=/path/to/powercomm-platform.")
endif()
set(POWERCOMM_PLATFORM_BUILD_CRYPTO OFF CACHE BOOL "Unused by product support" FORCE)
set(POWERCOMM_PLATFORM_BUILD_LICENSE OFF CACHE BOOL "Unused by product support" FORCE)
set(POWERCOMM_PLATFORM_BUILD_UPDATER OFF CACHE BOOL "Software updater not yet implemented" FORCE)
set(POWERCOMM_PLATFORM_BUILD_QRTRANSFER ON CACHE BOOL "Log QR transfer" FORCE)
set(POWERCOMM_PLATFORM_BUILD_EQUIPMENTICONS ON CACHE BOOL "Shared equipment SVG resources" FORCE)
set(POWERCOMM_PLATFORM_BUILD_LOGGING ON CACHE BOOL "Shared process logging runtime" FORCE)
set(POWERCOMM_PLATFORM_BUILD_TESTS OFF CACHE BOOL "Tests managed by consumer" FORCE)
set(POWERCOMM_PLATFORM_BUILD_EXAMPLES OFF CACHE BOOL "No platform examples" FORCE)
set(POWERCOMM_PLATFORM_QT_MAJOR 5 CACHE STRING "Match product Qt" FORCE)
add_subdirectory("${POWERCOMM_PLATFORM_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/powercomm-platform" EXCLUDE_FROM_ALL)

# Explicitly consume the pinned ZXing v2.3 source, including its binary QR writer.
set(PMG_ZXING_SOURCE_DIR "${POWERCOMM_PLATFORM_SOURCE_DIR}/3rdparty/zxing-cpp" CACHE PATH
    "ZXing-C++ 2.3 source directory")
if(NOT EXISTS "${PMG_ZXING_SOURCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR
        "ZXing-C++ source not found: ${PMG_ZXING_SOURCE_DIR}\n"
        "Provide the pinned ZXing-C++ 2.3.0 source in powercomm-platform/3rdparty/zxing-cpp, "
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
