cmake_minimum_required(VERSION 3.15)

project(windterm-patch-kit
        VERSION   1.2.0
        DESCRIPTION "WindTerm 2.7.0 Linux 运行时补丁套件(ANSI/VT + 字体栅格 + SGR 鼠标修复)"
        LANGUAGES C ASM)

# ----------------------------------------------------------------------------
# 平台守卫: 补丁地址针对 Linux x86_64 (ET_EXEC) 二进制, 其他平台无意义
# ----------------------------------------------------------------------------
if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64")
    message(FATAL_ERROR
        "windterm-patch-kit 仅支持 Linux x86_64 (当前: ${CMAKE_SYSTEM_NAME}/${CMAKE_SYSTEM_PROCESSOR})")
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

option(WT_BUILD_TRACE "构建诊断追踪探针 shadow 库"        ON)
option(WT_BUILD_PROBE "构建离线验证宿主 qt_probe"         OFF)
set(WT_QTCORE_DIR     "" CACHE PATH "WindTerm 自带 lib/ 目录(含 libQt5Core.so.5), 供 qt_probe 链接")

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# ----------------------------------------------------------------------------
# 公共编译参数
# ----------------------------------------------------------------------------
add_library(opts INTERFACE)
target_compile_options(opts INTERFACE -O2 -Wall -Wextra -Wshadow -fvisibility=hidden -fno-plt)

# ----------------------------------------------------------------------------
# 公共静态库(内部符号 hidden, 不污染进程符号空间)
# ----------------------------------------------------------------------------
add_library(common STATIC
    src/replacements.c
    src/xtest.c)
target_include_directories(common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(common PUBLIC opts ${CMAKE_DL_LIBS})
set_target_properties(common PROPERTIES POSITION_INDEPENDENT_CODE ON)

# 影子库统一形态: 部署名必须是 libXtst.so.6, 放 WindTerm lib/ 自动加载;
# 补丁与诊断探针互斥占用同一部署槽位, 各自输出到独立目录避免同名冲突。
function(wt_shadow tgt dir)
    set_target_properties(${tgt} PROPERTIES
        OUTPUT_NAME "Xtst" SUFFIX ".so.6"
        LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${dir})
    target_link_options(${tgt} PRIVATE -Wl,-soname,libXtst.so.6)
endfunction()

# ----------------------------------------------------------------------------
# 合并补丁: ANSI/VT(readAll 拦截 + .term 替换) + 字体栅格(洞穴 stub)单文件交付
# ----------------------------------------------------------------------------
add_library(patch SHARED
    src/shadow.c
    src/mouse_fix.c
    src/stub_ebp.s
    src/stub_r13.s
    src/stub_r12.s
    src/stub_r15.s
    src/stub_r14.s
    src/stub_common.s)
target_link_libraries(patch PRIVATE common)
wt_shadow(patch .)

# ----------------------------------------------------------------------------
# 诊断追踪探针(可选)
# ----------------------------------------------------------------------------
if(WT_BUILD_TRACE)
    add_library(trace SHARED src/trace.c)
    target_link_libraries(trace PRIVATE common)
    wt_shadow(trace diagnostics)
endif()

# ----------------------------------------------------------------------------
# 离线验证宿主 qt_probe(可选; 链接 WindTerm 自带 libQt5Core)
# ----------------------------------------------------------------------------
if(WT_BUILD_PROBE)
    if(NOT WT_QTCORE_DIR)
        message(FATAL_ERROR "WT_BUILD_PROBE=ON 需要同时设置 -DWT_QTCORE_DIR=<WindTerm_2.7.0>/lib")
    endif()
    find_library(WT_QT5CORE_LIB Qt5Core PATHS ${WT_QTCORE_DIR} NO_DEFAULT_PATH REQUIRED)
    add_executable(qt_probe test/qt_probe.c)
    target_link_libraries(qt_probe PRIVATE common ${WT_QT5CORE_LIB})
    set_target_properties(qt_probe PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
        BUILD_RPATH "${WT_QTCORE_DIR}")
endif()

# ----------------------------------------------------------------------------
# 鼠标协议探针: 在真实 WindTerm TTY 中验证 DECSET -> GUI 事件 -> PTY 字节
# ----------------------------------------------------------------------------
add_executable(mouse_probe test/mouse_probe.c)
set_target_properties(mouse_probe PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# ----------------------------------------------------------------------------
# stub 宽度判定离线 harness(无外部依赖, 直接编 stub 判定体)
# ----------------------------------------------------------------------------
add_executable(stub_harness test/stub_harness.c src/stub_r13.s src/stub_common.s)
set_target_properties(stub_harness PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# ----------------------------------------------------------------------------
# 安装规则: cmake --install . --prefix <dir>  →  lib/libXtst.so.6 + lib/diagnostics/
# ----------------------------------------------------------------------------
include(GNUInstallDirs)
install(TARGETS patch LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR})
if(TARGET trace)
    install(TARGETS trace LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/diagnostics)
endif()
if(TARGET qt_probe)
    install(TARGETS qt_probe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
install(PROGRAMS scripts/patchctl.sh DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES README.md DESTINATION ${CMAKE_INSTALL_DOCDIR})
install(FILES docs/INJECTION_RESEARCH.md docs/FONT_ALIGN_RESEARCH.md
        DESTINATION ${CMAKE_INSTALL_DOCDIR}/research)

message(STATUS "=== windterm-patch-kit ${PROJECT_VERSION} ===")
message(STATUS "构建类型: ${CMAKE_BUILD_TYPE}  追踪探针: ${WT_BUILD_TRACE}  qt_probe: ${WT_BUILD_PROBE}")
if(WT_BUILD_TRACE)
    message(STATUS "产物: ${CMAKE_BINARY_DIR}/libXtst.so.6 + ${CMAKE_BINARY_DIR}/diagnostics/libXtst.so.6")
else()
    message(STATUS "产物: ${CMAKE_BINARY_DIR}/libXtst.so.6")
endif()
