cmake_minimum_required(VERSION 3.10)

# MinGW 首次配置时，刚生成的 CompilerId*/a.exe 可能暂时无法读取。
# 仅让 CMake 从目标文件识别编译器，后续 ABI 检测和正式链接保持默认行为。
if(CMAKE_HOST_WIN32 AND CMAKE_GENERATOR STREQUAL "MinGW Makefiles")
    set(CMAKE_C_COMPILER_ID_FLAGS_ALWAYS "-c")
    set(CMAKE_CXX_COMPILER_ID_FLAGS_ALWAYS "-c")
endif()

# ------------------------------------------------------------
# 项目声明
# ------------------------------------------------------------
project(XJEngine LANGUAGES CXX)

option(XJ_BUILD_EDITOR "Build the editor application and its UI dependencies" ON)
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
if(XJ_BUILD_EDITOR)
    set(XJ_RUNTIME_DIR ${CMAKE_SOURCE_DIR}/bin)
else()
    # 独立构建不覆盖编辑器旁的可执行文件和项目资源。
    set(XJ_RUNTIME_DIR ${CMAKE_BINARY_DIR}/bin)
endif()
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
# 只有编辑器依赖 UI。
# ------------------------------------------------------------
add_subdirectory(Core)
if(XJ_BUILD_EDITOR)
    add_subdirectory(Editor)
endif()

if(XJ_BUILD_TESTS)
    enable_testing()
    add_subdirectory(Tests)
    message(STATUS "XJEngine tests: ON")
else()
    message(STATUS "XJEngine tests: OFF")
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
# MinGW 大目标文件
# ------------------------------------------------------------
if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
   add_compile_options(-Wa,-mbig-obj)
endif()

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
if(XJ_BUILD_EDITOR)
    add_executable(XJEngine Src/main.cpp Src/XJEditorApplication.cpp)
    target_link_libraries(XJEngine PRIVATE Editor)

    # 只有编辑器需要在 exe 旁准备可编辑的默认项目。
    add_custom_target(PrepareDefaultProject
        COMMAND ${CMAKE_COMMAND}
            "-Dtemplate_dir=${CMAKE_SOURCE_DIR}/Resource"
            "-Dproject_dir=${XJ_RUNTIME_DIR}/Resource"
            -P "${CMAKE_SOURCE_DIR}/cmake/SeedDefaultProject.cmake"
        VERBATIM
    )
    add_dependencies(PrepareDefaultProject CompileShaders)
    add_dependencies(XJEngine PrepareDefaultProject)
    copy_vulkan_runtime_dlls(
        TARGET XJEngine
        OUTPUT_DIR ${XJ_RUNTIME_DIR}
    )
endif()

if(XJ_BUILD_ASSET_EXAMPLES)
    add_subdirectory(Examples)
endif()

# ------------------------------------------------------------
# The default project is editable; rebuilding must not reset its assets.
# ------------------------------------------------------------
message(STATUS "XJEngine runtime dir  : ${XJ_RUNTIME_DIR}")
message(STATUS "XJEngine shader output: ${XJ_SHADER_OUTPUT_DIR}")
