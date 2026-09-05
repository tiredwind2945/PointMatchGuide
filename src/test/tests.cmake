# 由 src/CMakeLists.txt 在 BUILD_TESTING=ON 时 include。
# include 保持 src 目录上下文，以下源码路径和测试子目录仍相对 src 解析。

# 测试目标按生产模块拆分，入口只负责稳定的加载顺序。
include(${CMAKE_CURRENT_LIST_DIR}/cmake/loggingtests.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/cmake/platformnetworktests.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/cmake/projectdatatests.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/cmake/simulationtests.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/cmake/storetests.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/cmake/uitests.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/cmake/pointmatchtests.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/cmake/toolstests.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/cmake/packagingtests.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/cmake/testproperties.cmake)
