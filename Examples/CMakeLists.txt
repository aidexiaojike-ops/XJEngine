# 每个示例都有自己的 main，独立 Game 只链接 Core。
foreach(tool IN ITEMS XJPack XJPackageCheck XJGameStartup)
    add_executable(${tool} Private/${tool}.cpp)
    target_link_libraries(${tool} PRIVATE Core)
endforeach()

add_dependencies(XJPack CompileShaders)
copy_vulkan_runtime_dlls(
    TARGET XJGameStartup
    OUTPUT_DIR ${XJ_RUNTIME_DIR}
)

if(XJ_BUILD_TESTS)
    add_test(NAME XJAssetPackageRoundTrip
        COMMAND ${CMAKE_COMMAND}
            "-DPACK=$<TARGET_FILE:XJPack>"
            "-DCHECK=$<TARGET_FILE:XJPackageCheck>"
            "-DRESOURCE=${PROJECT_SOURCE_DIR}/Resource"
            -P "${PROJECT_SOURCE_DIR}/Tests/Asset/XJAssetPackageRoundTrip.cmake")
endif()
