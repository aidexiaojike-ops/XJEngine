cmake_minimum_required(VERSION 3.10)

# ------------------------------------------------------------
# 项目声明
# ------------------------------------------------------------
project(XJEngine LANGUAGES CXX)

option(XJ_BUILD_TESTS "Build XJEngine first-party tests" OFF)
option(XJ_BUILD_ASSET_EXAMPLES "Build asset packaging and standalone startup examples" OFF)

# ------------------------------------------------------------
# 基础编译设置
# ------------------------------------------------------------
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# ------------------------------------------------------------
# 【★ 核心】统一运行期输出目录（引擎级约定）
# 所有配置（Debug / Release）都输出到 bin/
#
# Seed the editable project beside the executable from the source template.
# ------------------------------------------------------------
set(XJ_RUNTIME_DIR        ${CMAKE_SOURCE_DIR}/bin)
set(XJ_SHADER_OUTPUT_DIR  ${CMAKE_SOURCE_DIR}/Resource/Shader)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${XJ_RUNTIME_DIR})
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_DEBUG ${XJ_RUNTIME_DIR})
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE ${XJ_RUNTIME_DIR})

# ------------------------------------------------------------
# 【★ 运行期目录准备】
# exe 与日志输出目录。
# ------------------------------------------------------------
add_custom_target(PrepareRuntimeDirs
    COMMAND ${CMAKE_COMMAND} -E make_directory ${XJ_RUNTIME_DIR}
    COMMAND ${CMAKE_COMMAND} -E make_directory ${XJ_RUNTIME_DIR}/log
)

# ------------------------------------------------------------
# CMake 模块路径
# ------------------------------------------------------------
list(APPEND CMAKE_MODULE_PATH
    ${CMAKE_SOURCE_DIR}/cmake
)

# ------------------------------------------------------------
# 引入 CMake 功能模块
# ------------------------------------------------------------
include(SetupVulkanSDK)  # Resolve Vulkan SDK from env/local cache/download
include(SPIR-V)          # Shader → SPIR-V 编译
include(FindVulkanDLLs)  # Vulkan Runtime DLL 查找 / 拷贝

# ------------------------------------------------------------
# 外部 / 平台模块
# ------------------------------------------------------------
include(${CMAKE_SOURCE_DIR}/cmake/ThirdParty.cmake)
add_subdirectory(Platform)

# ------------------------------------------------------------
# Core 模块（可选，如果存在）
# ------------------------------------------------------------
if(EXISTS ${CMAKE_SOURCE_DIR}/Core/CMakeLists.txt)
    add_subdirectory(Core)
    message(STATUS "Core module: ON")
else()
    message(STATUS "Core module: OFF (Core/CMakeLists.txt not found)")
endif()

if(XJ_BUILD_TESTS)
    enable_testing()
    add_subdirectory(Tests)
    message(STATUS "XJEngine tests: ON")
else()
    message(STATUS "XJEngine tests: OFF")
endif()
# ------------------------------------------------------------
# Editor  模块（可选，如果存在）
# ------------------------------------------------------------
if(EXISTS ${CMAKE_SOURCE_DIR}/Editor/CMakeLists.txt)
    add_subdirectory(Editor)
    message(STATUS "Editor module: ON")
else()
    message(STATUS "Editor module: OFF (Editor/CMakeLists.txt not found)")
endif()
# ------------------------------------------------------------
# UTF-8
# ------------------------------------------------------------
# 为 MSVC 编译器添加 UTF-8 支持
if(MSVC)
    add_compile_options(/utf-8)
    message(STATUS "MSVC: Enabled UTF-8 support (/utf-8)")
endif()

# 为 Clang/GCC/MinGW 编译器添加 UTF-8 支持
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang" OR CMAKE_CXX_COMPILER_ID STREQUAL "GCC")
    add_compile_options(-finput-charset=UTF-8 -fexec-charset=UTF-8)
    message(STATUS "GCC/Clang/MinGW: Enabled UTF-8 support (-finput-charset=UTF-8 -fexec-charset=UTF-8)")
endif()
# ------------------------------------------------------------
# 主程序源文件
# ------------------------------------------------------------
file(GLOB ENGINE_SRC
    ${CMAKE_SOURCE_DIR}/Src/*.cpp
)
#代码量过大  添加编译
if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
   add_compile_options(-Wa,-mbig-obj)
endif()

add_executable(XJEngine ${ENGINE_SRC})#会打开cmd
#add_executable(XJEngine WIN32 ${ENGINE_SRC})

target_link_libraries(XJEngine
    PRIVATE Platform
    PRIVATE Core # 如果 Core 模块存在，则链接它
    PRIVATE Editor
)

# ------------------------------------------------------------
# 【★ Shader 编译（不进 exe）】
# 构建期资源 → 源项目 Resource/Shader（.spv 与 .xjshader 同源）
# ------------------------------------------------------------
spirv_compile(
    TARGET CompileShaders
    SOURCE_DIR ${CMAKE_SOURCE_DIR}/Resource/Shader
    OUTPUT_DIR ${XJ_SHADER_OUTPUT_DIR}
)

# Shader 必须先于 exe
add_dependencies(CompileShaders PrepareRuntimeDirs)
add_custom_target(PrepareDefaultProject
    COMMAND ${CMAKE_COMMAND}
        "-Dtemplate_dir=${CMAKE_SOURCE_DIR}/Resource"
        "-Dproject_dir=${XJ_RUNTIME_DIR}/Resource"
        -P "${CMAKE_SOURCE_DIR}/cmake/SeedDefaultProject.cmake"
    VERBATIM
)
add_dependencies(PrepareDefaultProject CompileShaders)
add_dependencies(XJEngine PrepareDefaultProject)

# ------------------------------------------------------------
# 【★ Vulkan Runtime DLL】
# 保证 exe 同目录可运行
# ------------------------------------------------------------
copy_vulkan_runtime_dlls(
    TARGET XJEngine
    OUTPUT_DIR ${XJ_RUNTIME_DIR}
)

if(XJ_BUILD_ASSET_EXAMPLES)
    add_subdirectory(Examples)
endif()

# ------------------------------------------------------------
# The default project is editable; rebuilding must not reset its assets.
# ------------------------------------------------------------
message(STATUS "XJEngine runtime dir  : ${XJ_RUNTIME_DIR}")
message(STATUS "XJEngine shader output: ${XJ_SHADER_OUTPUT_DIR}")
