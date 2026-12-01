cmake_minimum_required(VERSION 3.10)

project(HAIKANG_CAMERA_SKILL VERSION 1.0.5 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# 单独 configure 时默认 Release（和顶层工程保持一致）；用 -DCMAKE_BUILD_TYPE=Debug 可覆盖
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# ============================================================
# 目录
# ============================================================
# 顶层工程根目录：<repo> 或发布包根 <release>/<ver>/<os>
# @note 一律用 CMAKE_CURRENT_SOURCE_DIR 而不是 CMAKE_SOURCE_DIR：
#       本文件被 add_subdirectory() 引入时 CMAKE_SOURCE_DIR 会变成顶层目录，
#       用 CMAKE_SOURCE_DIR 会让 include 路径整个错位。
set(SKILLCONTROL_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")

# 输出目录（要和 config.json 里的 url 对上）
#   Windows : SHARED 库属于 RUNTIME 产物 → 本来就是 build/bin
#   Linux   : SHARED 库默认属于 LIBRARY 产物 → 默认会落到 build/lib
# 这里把两边都统一到 build/bin，好处是 config.json 里的 url 可以写成**不带扩展名**的
#   "build\\bin\\libHAIKANG_CAMERA"
# 由宿主的 LoadSkills 按平台补 ".dll" / ".so"（见 tools/loadskills.cpp 的 LIB_EXTENSION），
# 于是一份 config.json 在 Windows 和 Linux 上都能定位到产物，不用来回改。
# lib/ 只留给导入库 / 静态库（Windows 的 .dll.a）。
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

# ============================================================
# 依赖包
# ============================================================
find_package(OpenCV REQUIRED)
find_package(fmt REQUIRED)
find_package(spdlog REQUIRED)
find_package(nlohmann_json REQUIRED)
find_package(yaml-cpp REQUIRED)

if(NOT TARGET yaml-cpp::yaml-cpp)
    if(TARGET yaml-cpp)
        add_library(yaml-cpp::yaml-cpp ALIAS yaml-cpp)
    else()
        message(FATAL_ERROR "yaml-cpp target not found")
    endif()
endif()

# ============================================================
# 海康 MVS SDK
# ============================================================
set(MVS_ROOT "" CACHE PATH "海康 MVS SDK 根目录")
set(MVS_INCLUDE_DIR "" CACHE PATH "海康 MVS SDK 头文件目录")
set(MVS_IMPORT_LIB "" CACHE FILEPATH "海康 MVS SDK 导入库路径")

if(NOT MVS_ROOT)
    if(WIN32)
        set(MVS_ROOT "E:/APP/MVS/")
    else()
        set(MVS_ROOT "/opt/MVS")
    endif()
endif()

if(NOT MVS_INCLUDE_DIR)
    if(WIN32)
        set(MVS_INCLUDE_DIR "${MVS_ROOT}/Development/Includes")
    else()
        set(MVS_INCLUDE_DIR "${MVS_ROOT}/include")
    endif()
endif()

if(NOT MVS_IMPORT_LIB)
    if(WIN32)
        file(GLOB MVS_IMPORT_CANDIDATES
            "${MVS_ROOT}/Development/Win64/*/MvCameraControl.lib"
            "${MVS_ROOT}/Development/Win64/*/libMvCameraControl.dll.a"
            "${MVS_ROOT}/Development/Libraries/win64/MvCameraControl.lib"
            "${MVS_ROOT}/Development/Libraries/win64/libMvCameraControl.dll.a"
            "${MVS_ROOT}/lib/64/MvCameraControl.lib")
    else()
        set(MVS_IMPORT_CANDIDATES "${MVS_ROOT}/lib/64/libMvCameraControl.so")
    endif()
    list(LENGTH MVS_IMPORT_CANDIDATES MVS_IMPORT_COUNT)
    if(MVS_IMPORT_COUNT GREATER 0)
        list(GET MVS_IMPORT_CANDIDATES 0 MVS_IMPORT_LIB)
    endif()
endif()

if(MVS_IMPORT_LIB AND EXISTS "${MVS_IMPORT_LIB}")
    get_filename_component(MVS_LIB_DIR "${MVS_IMPORT_LIB}" DIRECTORY)
    link_directories("${MVS_LIB_DIR}")
else()
    message(WARNING "haikang_camera: 找不到 MVS 导入库，请使用 -DMVS_ROOT=... 或 -DMVS_IMPORT_LIB=...")
endif()

# 提前校验一下 SDK 真的在那，避免编完才发现是运行时问题
if(NOT MVS_IMPORT_LIB OR NOT EXISTS "${MVS_IMPORT_LIB}")
    message(WARNING "haikang_camera: 找不到 MVS 库: ${MVS_IMPORT_LIB}（请确认 MVS SDK 已安装到 ${MVS_ROOT}）")
endif()
message(STATUS "haikang_camera: MVS_INCLUDE_DIR = ${MVS_INCLUDE_DIR}")
message(STATUS "haikang_camera: MVS_IMPORT_LIB  = ${MVS_IMPORT_LIB}")
message(STATUS "haikang_camera: MVS_LIB_DIR     = ${MVS_LIB_DIR}")

# ============================================================
# 定位框架库 libtools
# ============================================================
# 三种布局都要支持：
#   发布布局  <release>/win/skills/<技能>/    → <release>/win/libtools.dll
#             <release>/linux/skills/<技能>/  → <release>/linux/libtools.so
#   源码树    <repo>/skills/<技能>/           → <repo>/build/bin/libtools.dll  (Windows 运行时产物)
#                                              <repo>/build/lib/libtools.so    (Linux 运行时产物)
# @note 旧版本写死 ${CMAKE_SOURCE_DIR}/../../libtools.dll：
#       它在发布布局下成立，但在源码树里指向 <repo>/libtools.dll —— 那个文件不存在，
#       而且这里没有兜底，所以在源码树里根本 configure/link 不过去。
#       想要人为指定时用 -DSKILLCONTROL_TOOLS_LIB=<路径>。
set(SKILLCONTROL_TOOLS_LIB "" CACHE FILEPATH "手动指定 libtools 动态库路径（留空则自动探测）")
set(SKILLCONTROL_GROUP_LIB "" CACHE FILEPATH "手动指定 libgroup 动态库路径（留空则自动探测）")

# ★ 按平台决定文件名，避免 Windows 下误选到 Linux 的 .so（反之亦然）
if(WIN32)
    set(_tools_names "libtools.dll")
else()
    set(_tools_names "libtools.so")
endif()

set(_tools_candidates "${SKILLCONTROL_TOOLS_LIB}")
foreach(_n IN LISTS _tools_names)
    list(APPEND _tools_candidates
        "${SKILLCONTROL_ROOT}/${_n}"              # 发布布局
        "${SKILLCONTROL_ROOT}/build/bin/${_n}"    # 源码树 bin/
        "${SKILLCONTROL_ROOT}/build/lib/${_n}"    # 源码树 lib/
    )
endforeach()

set(TOOLS_LIB "")
foreach(_cand IN LISTS _tools_candidates)
    if(_cand AND EXISTS "${_cand}")
        set(TOOLS_LIB "${_cand}")
        break()
    endif()
endforeach()

if(NOT TOOLS_LIB)
    message(FATAL_ERROR
        "找不到框架库 libtools，请先在顶层工程里构建 tools（cmake --build build），"
        "或用 -DSKILLCONTROL_TOOLS_LIB=<路径> 指定。已尝试:\n  "
        "${_tools_candidates}")
endif()
message(STATUS "haikang_camera: libtools = ${TOOLS_LIB}")
if(NOT SKILLCONTROL_GROUP_LIB)
    if(WIN32)
        set(_group_name "libgroup.dll")
    else()
        set(_group_name "libgroup.so")
    endif()
    foreach(_cand "${SKILLCONTROL_ROOT}/build/bin/${_group_name}" "${SKILLCONTROL_ROOT}/build/lib/${_group_name}" "${SKILLCONTROL_ROOT}/${_group_name}")
        if(EXISTS "${_cand}")
            set(SKILLCONTROL_GROUP_LIB "${_cand}")
            break()
        endif()
    endforeach()
endif()
if(NOT SKILLCONTROL_GROUP_LIB)
    message(FATAL_ERROR "找不到 libgroup，请先构建主工程")
endif()
message(STATUS "haikang_camera: libgroup = ${SKILLCONTROL_GROUP_LIB}")

# ============================================================
# 目标
# ============================================================
set(SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/src/camera.cpp
)

add_library(HAIKANG_CAMERA SHARED ${SOURCES})

target_include_directories(HAIKANG_CAMERA
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include   # 技能自己的 include
        ${SKILLCONTROL_ROOT}/include          # 主工程 include（skillscontrol.hpp / tools/）
        ${OpenCV_INCLUDE_DIRS}
        ${MVS_INCLUDE_DIR}
)

# 海康 SDK 是 MSVC 编的，MinGW 下静态链接 gcc/stdc++ 运行时少一层 DLL 依赖
if(MINGW)
    target_link_options(HAIKANG_CAMERA PRIVATE
        -static-libgcc
        -static-libstdc++
    )
endif()

target_link_libraries(HAIKANG_CAMERA
    PUBLIC
        ${TOOLS_LIB}
        ${SKILLCONTROL_GROUP_LIB}
        ${MVS_IMPORT_LIB}     # ★ 现在有值了，海康 SDK 会真正链上
        ${OpenCV_LIBS}
        fmt::fmt
        spdlog::spdlog
        nlohmann_json::nlohmann_json
        yaml-cpp::yaml-cpp
        ${CMAKE_DL_LIBS}      # Linux: dladdr —— 用本 .so 自己的位置定位 config.yaml
)

# ============================================================
# rpath：运行时能找到框架库和海康运行时库
# ============================================================
# 直接指向"实际找到那个文件"所在目录，源码树和发布布局都能覆盖。
# Windows 下 rpath 被忽略（靠 PATH 和 exe 同目录），无副作用。
# @note 原来是 ${MVS_DIR}（未定义），改成 ${MVS_LIB_DIR}，否则运行时 ldd 找不到
#       libMvCameraControl.so，还是会报 undefined symbol。
get_filename_component(TOOLS_LIB_DIR "${TOOLS_LIB}" DIRECTORY)

set_target_properties(HAIKANG_CAMERA PROPERTIES
    BUILD_RPATH   "${MVS_LIB_DIR};${TOOLS_LIB_DIR};${SKILLCONTROL_ROOT}"
    INSTALL_RPATH "${MVS_LIB_DIR};${TOOLS_LIB_DIR};${SKILLCONTROL_ROOT}"
)
