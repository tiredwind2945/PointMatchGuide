# 同步 compile_commands.json 到源码目录（供 clangd 使用）
#
# 说明：只有 Makefile / Ninja 生成器会产出 compile_commands.json，
# Visual Studio 生成器（CMake < 3.28）不产出，源文件不存在时直接跳过。
# 调用方式：
#   cmake -DSRC_CC=<build目录>/compile_commands.json
#         -DDST_CC=<源码目录>/compile_commands.json
#         -P sync_compile_commands.cmake
if(EXISTS "${SRC_CC}")
    execute_process(
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SRC_CC}" "${DST_CC}"
    )
endif()
