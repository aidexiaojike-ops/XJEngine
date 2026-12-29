add_executable(XJScriptLexerTests
    ${CMAKE_CURRENT_SOURCE_DIR}/Script/XJScriptLexerTests.cpp
    ${PROJECT_SOURCE_DIR}/Core/Private/Script/Language/XJScriptLexer.cpp
)

target_include_directories(XJScriptLexerTests
    PRIVATE
        ${PROJECT_SOURCE_DIR}/Core/Public
)

target_compile_features(XJScriptLexerTests PRIVATE cxx_std_20)

add_test(
    NAME XJScriptLexerTests
    COMMAND $<TARGET_FILE:XJScriptLexerTests>
)

add_executable(XJScriptParserTests
    ${CMAKE_CURRENT_SOURCE_DIR}/Script/XJScriptParserTests.cpp
    ${PROJECT_SOURCE_DIR}/Core/Private/Script/Language/XJScriptLexer.cpp
    ${PROJECT_SOURCE_DIR}/Core/Private/Script/Language/XJScriptParser.cpp
)

target_include_directories(XJScriptParserTests
    PRIVATE
        ${PROJECT_SOURCE_DIR}/Core/Public
)

target_compile_features(XJScriptParserTests PRIVATE cxx_std_20)

add_test(
    NAME XJScriptParserTests
    COMMAND $<TARGET_FILE:XJScriptParserTests>
)

add_executable(XJScriptSemanticAnalyzerTests
    ${CMAKE_CURRENT_SOURCE_DIR}/Script/XJScriptSemanticAnalyzerTests.cpp
    ${PROJECT_SOURCE_DIR}/Core/Private/Script/Language/XJScriptLexer.cpp
    ${PROJECT_SOURCE_DIR}/Core/Private/Script/Language/XJScriptParser.cpp
    ${PROJECT_SOURCE_DIR}/Core/Private/Script/Language/XJScriptSemanticAnalyzer.cpp
)

target_include_directories(XJScriptSemanticAnalyzerTests
    PRIVATE
        ${PROJECT_SOURCE_DIR}/Core/Public
)

target_compile_features(XJScriptSemanticAnalyzerTests PRIVATE cxx_std_20)

add_test(
    NAME XJScriptSemanticAnalyzerTests
    COMMAND $<TARGET_FILE:XJScriptSemanticAnalyzerTests>
)

add_executable(XJScriptCompilerTests
    ${CMAKE_CURRENT_SOURCE_DIR}/Script/XJScriptCompilerTests.cpp
    ${PROJECT_SOURCE_DIR}/Core/Private/Script/Language/XJScriptLexer.cpp
    ${PROJECT_SOURCE_DIR}/Core/Private/Script/Language/XJScriptParser.cpp
    ${PROJECT_SOURCE_DIR}/Core/Private/Script/Language/XJScriptSemanticAnalyzer.cpp
    ${PROJECT_SOURCE_DIR}/Core/Private/Script/Compiler/XJScriptCompiler.cpp
    ${PROJECT_SOURCE_DIR}/Core/Private/Script/Bytecode/XJScriptBytecodeVerifier.cpp
)

target_include_directories(XJScriptCompilerTests
    PRIVATE
        ${PROJECT_SOURCE_DIR}/Core/Public
)

target_compile_features(XJScriptCompilerTests PRIVATE cxx_std_20)

add_test(
    NAME XJScriptCompilerTests
    COMMAND $<TARGET_FILE:XJScriptCompilerTests>
)

add_executable(XJScriptBytecodeVerifierTests
    ${CMAKE_CURRENT_SOURCE_DIR}/Script/XJScriptBytecodeVerifierTests.cpp
    ${PROJECT_SOURCE_DIR}/Core/Private/Script/Bytecode/XJScriptBytecodeVerifier.cpp
)

target_include_directories(XJScriptBytecodeVerifierTests
    PRIVATE
        ${PROJECT_SOURCE_DIR}/Core/Public
)

target_compile_features(XJScriptBytecodeVerifierTests PRIVATE cxx_std_20)

add_test(
    NAME XJScriptBytecodeVerifierTests
    COMMAND $<TARGET_FILE:XJScriptBytecodeVerifierTests>
)

add_executable(XJScriptRuntimeTests
    ${CMAKE_CURRENT_SOURCE_DIR}/Script/XJScriptRuntimeTests.cpp
    ${PROJECT_SOURCE_DIR}/Core/Private/Script/Language/XJScriptLexer.cpp
    ${PROJECT_SOURCE_DIR}/Core/Private/Script/Language/XJScriptParser.cpp
    ${PROJECT_SOURCE_DIR}/Core/Private/Script/Language/XJScriptSemanticAnalyzer.cpp
    ${PROJECT_SOURCE_DIR}/Core/Private/Script/Compiler/XJScriptCompiler.cpp
    ${PROJECT_SOURCE_DIR}/Core/Private/Script/Bytecode/XJScriptBytecodeVerifier.cpp
    ${PROJECT_SOURCE_DIR}/Core/Private/Script/Runtime/XJScriptRuntime.cpp
)

target_include_directories(XJScriptRuntimeTests
    PRIVATE
        ${PROJECT_SOURCE_DIR}/Core/Public
)

target_compile_features(XJScriptRuntimeTests PRIVATE cxx_std_20)

add_test(
    NAME XJScriptRuntimeTests
    COMMAND $<TARGET_FILE:XJScriptRuntimeTests>
)


add_executable(
    XJEcsScriptNativeInvokerTests
    ${CMAKE_CURRENT_SOURCE_DIR}/Script/XJEcsScriptNativeInvokerTests.cpp
)

target_link_libraries(
    XJEcsScriptNativeInvokerTests
    PRIVATE
        Core
)

target_compile_features(
    XJEcsScriptNativeInvokerTests
    PRIVATE
        cxx_std_20
)

add_test(
    NAME XJEcsScriptNativeInvokerTests
    COMMAND
        $<TARGET_FILE:XJEcsScriptNativeInvokerTests>
)

add_executable(
    XJScriptAssetCompilerTests
    ${CMAKE_CURRENT_SOURCE_DIR}/Script/XJScriptAssetCompilerTests.cpp
)

target_link_libraries(
    XJScriptAssetCompilerTests
    PRIVATE
        Core
)

target_compile_features(
    XJScriptAssetCompilerTests
    PRIVATE
        cxx_std_20
)

add_test(
    NAME XJScriptAssetCompilerTests
    COMMAND
        $<TARGET_FILE:XJScriptAssetCompilerTests>
)

add_executable(
    XJScriptAssetLoaderTests
    ${CMAKE_CURRENT_SOURCE_DIR}/Script/XJScriptAssetLoaderTests.cpp
)

target_link_libraries(
    XJScriptAssetLoaderTests
    PRIVATE
        Core
)

target_compile_features(
    XJScriptAssetLoaderTests
    PRIVATE
        cxx_std_20
)

add_test(
    NAME XJScriptAssetLoaderTests
    COMMAND
        $<TARGET_FILE:XJScriptAssetLoaderTests>
)

add_executable(
    XJScriptComponentTests
    ${CMAKE_CURRENT_SOURCE_DIR}/Script/XJScriptComponentTests.cpp
)

target_link_libraries(
    XJScriptComponentTests
    PRIVATE
        Core
)

target_compile_features(
    XJScriptComponentTests
    PRIVATE
        cxx_std_20
)

add_test(
    NAME XJScriptComponentTests
    COMMAND
        $<TARGET_FILE:XJScriptComponentTests>
)

add_executable(
    XJScriptSceneSerializationTests
    ${CMAKE_CURRENT_SOURCE_DIR}/Script/XJScriptSceneSerializationTests.cpp
)

target_link_libraries(
    XJScriptSceneSerializationTests
    PRIVATE
        Core
)

target_compile_features(
    XJScriptSceneSerializationTests
    PRIVATE
        cxx_std_20
)

add_test(
    NAME XJScriptSceneSerializationTests
    COMMAND
        $<TARGET_FILE:XJScriptSceneSerializationTests>
)

if(XJ_BUILD_EDITOR)
    add_executable(
        XJEditorScriptAssetTests
        ${CMAKE_CURRENT_SOURCE_DIR}/Script/XJEditorScriptAssetTests.cpp
    )

    target_link_libraries(
        XJEditorScriptAssetTests
        PRIVATE
            Editor
            Core
    )

    target_compile_features(
        XJEditorScriptAssetTests
        PRIVATE
            cxx_std_20
    )

    if(MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(XJEditorScriptAssetTests PRIVATE -Wa,-mbig-obj)
    endif()

    add_test(
        NAME XJEditorScriptAssetTests
        COMMAND
            $<TARGET_FILE:XJEditorScriptAssetTests>
    )
endif()

add_executable(
    XJScriptSystemTests
    ${CMAKE_CURRENT_SOURCE_DIR}/Script/XJScriptSystemTests.cpp
)

target_link_libraries(
    XJScriptSystemTests
    PRIVATE
        Core
)

target_compile_features(
    XJScriptSystemTests
    PRIVATE
        cxx_std_20
)

add_test(
    NAME XJScriptSystemTests
    COMMAND
        $<TARGET_FILE:XJScriptSystemTests>
)

add_executable(XJPrefabTests Asset/XJPrefabTests.cpp)
target_link_libraries(XJPrefabTests PRIVATE Core)
if(MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(XJPrefabTests PRIVATE -Wa,-mbig-obj)
endif()
add_test(NAME XJPrefabTests COMMAND $<TARGET_FILE:XJPrefabTests>)

add_executable(XJMaterialStateTests
    ${CMAKE_CURRENT_SOURCE_DIR}/Render/XJMaterialStateTests.cpp
)
target_link_libraries(XJMaterialStateTests PRIVATE Core)
target_compile_features(XJMaterialStateTests PRIVATE cxx_std_20)
add_test(NAME XJMaterialStateTests COMMAND $<TARGET_FILE:XJMaterialStateTests>)

add_executable(XJGPUResourceLifetimeTests Render/XJGPUResourceLifetimeTests.cpp)
target_link_libraries(XJGPUResourceLifetimeTests PRIVATE Platform)
add_test(NAME XJGPUResourceLifetimeTests COMMAND $<TARGET_FILE:XJGPUResourceLifetimeTests>)
set_tests_properties(XJGPUResourceLifetimeTests PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 30)

add_executable(XJScriptNativeContractTests
    ${CMAKE_CURRENT_SOURCE_DIR}/Script/XJScriptNativeContractTests.cpp
)

target_include_directories(XJScriptNativeContractTests PRIVATE
    ${PROJECT_SOURCE_DIR}/Core/Public
    ${PROJECT_SOURCE_DIR}/ThirdParty/spdlog
)

target_compile_features(
    XJScriptNativeContractTests PRIVATE cxx_std_20
)

add_test(
    NAME XJScriptNativeContractTests
    COMMAND $<TARGET_FILE:XJScriptNativeContractTests>
)

if(XJ_BUILD_EDITOR)
    add_executable(XJViewportDisplayTests Render/XJViewportDisplayTests.cpp)
    target_link_libraries(XJViewportDisplayTests PRIVATE Editor Core)
    target_compile_features(XJViewportDisplayTests PRIVATE cxx_std_20)
    add_test(NAME XJViewportDisplayTests COMMAND $<TARGET_FILE:XJViewportDisplayTests>)
endif()

add_executable(XJScriptValueIntegrationTests
    ${CMAKE_CURRENT_SOURCE_DIR}/Script/XJScriptValueIntegrationTests.cpp
)
target_link_libraries(XJScriptValueIntegrationTests PRIVATE Core)
target_compile_features(XJScriptValueIntegrationTests PRIVATE cxx_std_20)
if(MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(XJScriptValueIntegrationTests PRIVATE -Wa,-mbig-obj)
endif()
add_test(NAME XJScriptValueIntegrationTests COMMAND $<TARGET_FILE:XJScriptValueIntegrationTests>)

add_executable(XJScriptHostServicesTests
    ${CMAKE_CURRENT_SOURCE_DIR}/Script/XJScriptHostServicesTests.cpp
)
target_link_libraries(XJScriptHostServicesTests PRIVATE Core)
target_compile_features(XJScriptHostServicesTests PRIVATE cxx_std_20)
target_compile_definitions(XJScriptHostServicesTests PRIVATE XJ_TEST_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
if(MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(XJScriptHostServicesTests PRIVATE -Wa,-mbig-obj)
endif()
add_test(NAME XJScriptHostServicesTests COMMAND $<TARGET_FILE:XJScriptHostServicesTests>)

add_executable(XJTransformComponentTests
    ${CMAKE_CURRENT_SOURCE_DIR}/Script/XJTransformComponentTests.cpp
    ${PROJECT_SOURCE_DIR}/Core/Private/ECS/Component/XJTransformComponent.cpp
    ${PROJECT_SOURCE_DIR}/Core/Private/ECS/XJScene.cpp
    ${PROJECT_SOURCE_DIR}/Core/Private/ECS/XJEntityFactory.cpp
    ${PROJECT_SOURCE_DIR}/Core/Private/ECS/XJNode.cpp
    ${PROJECT_SOURCE_DIR}/Core/Private/ECS/XJUUID.cpp
)

# 独立验证 Transform 基础层，不引入 GPU/编辑器依赖。
target_include_directories(XJTransformComponentTests PRIVATE
    ${PROJECT_SOURCE_DIR}/Core/Public
)
target_compile_definitions(XJTransformComponentTests PRIVATE GLM_ENABLE_EXPERIMENTAL)
target_link_libraries(
    XJTransformComponentTests
    PRIVATE
        EnTT::EnTT
        glm::glm-header-only
        spdlog
)

target_compile_features(
    XJTransformComponentTests
    PRIVATE
        cxx_std_20
)

if(MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(
        XJTransformComponentTests
        PRIVATE
            -Wa,-mbig-obj
    )
endif()

add_test(
    NAME XJTransformComponentTests
    COMMAND
        $<TARGET_FILE:XJTransformComponentTests>
)

if(XJ_BUILD_EDITOR)
    add_executable(XJTransformIntegrationTests
        ${CMAKE_CURRENT_SOURCE_DIR}/ECS/XJTransformIntegrationTests.cpp
    )
    target_link_libraries(XJTransformIntegrationTests PRIVATE Editor Core)
    target_compile_features(XJTransformIntegrationTests PRIVATE cxx_std_20)
    if(MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(XJTransformIntegrationTests PRIVATE -Wa,-mbig-obj)
    endif()
    add_test(NAME XJTransformIntegrationTests COMMAND $<TARGET_FILE:XJTransformIntegrationTests>)

    add_executable(XJTransformAcceptanceTests ECS/XJTransformAcceptanceTests.cpp)
    target_link_libraries(XJTransformAcceptanceTests PRIVATE Editor Core)
    target_compile_features(XJTransformAcceptanceTests PRIVATE cxx_std_20)
    if(MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(XJTransformAcceptanceTests PRIVATE -Wa,-mbig-obj)
    endif()
    add_test(NAME XJTransformAcceptanceTests COMMAND $<TARGET_FILE:XJTransformAcceptanceTests>)

    add_executable(XJEditorWorldGridLayoutTests
        ${CMAKE_CURRENT_SOURCE_DIR}/Editor/XJEditorWorldGridLayoutTests.cpp
        ${PROJECT_SOURCE_DIR}/Editor/Private/Tools/XJEditorWorldGridLayout.cpp
    )

    target_include_directories(XJEditorWorldGridLayoutTests
        PRIVATE
            ${PROJECT_SOURCE_DIR}/Editor/Public
    )

    target_link_libraries(XJEditorWorldGridLayoutTests
        PRIVATE
            Platform
    )

    target_compile_features(XJEditorWorldGridLayoutTests
        PRIVATE
            cxx_std_20
    )

    add_test(
        NAME XJEditorWorldGridLayoutTests
        COMMAND $<TARGET_FILE:XJEditorWorldGridLayoutTests>
    )

    add_executable(XJTransformGizmoGeometryTests
        ${CMAKE_CURRENT_SOURCE_DIR}/Editor/XJTransformGizmoGeometryTests.cpp
        ${PROJECT_SOURCE_DIR}/Editor/Private/Tools/XJTransformGizmoGeometry.cpp
        ${PROJECT_SOURCE_DIR}/Editor/Private/Tools/XJTransformGizmoInteractionMath.cpp
    )

    target_include_directories(XJTransformGizmoGeometryTests
        PRIVATE
            ${PROJECT_SOURCE_DIR}/Editor/Public
    )

    target_link_libraries(XJTransformGizmoGeometryTests
        PRIVATE
            Platform
    )

    target_compile_features(XJTransformGizmoGeometryTests
        PRIVATE
            cxx_std_20
    )

    add_test(
        NAME XJTransformGizmoGeometryTests
        COMMAND $<TARGET_FILE:XJTransformGizmoGeometryTests>
    )

    add_executable(XJGizmoTransactionTests
        ${CMAKE_CURRENT_SOURCE_DIR}/Editor/XJGizmoTransactionTests.cpp
    )

    target_link_libraries(XJGizmoTransactionTests
        PRIVATE
            Editor
            Core
    )

    target_compile_features(XJGizmoTransactionTests
        PRIVATE
            cxx_std_20
    )

    if(MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(XJGizmoTransactionTests
            PRIVATE
                -Wa,-mbig-obj
        )
    endif()

    add_test(
        NAME XJGizmoTransactionTests
        COMMAND $<TARGET_FILE:XJGizmoTransactionTests>
    )

    add_executable(XJOutlineNormalsTests
        ${CMAKE_CURRENT_SOURCE_DIR}/Editor/XJOutlineNormalsTests.cpp
        ${PROJECT_SOURCE_DIR}/Editor/Private/Tools/XJOutlineNormals.cpp
    )

    target_include_directories(XJOutlineNormalsTests
        PRIVATE
            ${PROJECT_SOURCE_DIR}/Editor/Public
    )

    target_link_libraries(XJOutlineNormalsTests
        PRIVATE
            glm::glm-header-only
            spdlog
    )

    target_compile_features(XJOutlineNormalsTests
        PRIVATE
            cxx_std_20
    )

    add_test(
        NAME XJOutlineNormalsTests
        COMMAND $<TARGET_FILE:XJOutlineNormalsTests>
    )

    add_executable(XJPhysicsSettingsTests Physics/XJPhysicsSettingsTests.cpp)
    target_link_libraries(XJPhysicsSettingsTests PRIVATE Editor Core)
    target_compile_features(XJPhysicsSettingsTests PRIVATE cxx_std_20)
    if(MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_compile_options(XJPhysicsSettingsTests PRIVATE -Wa,-mbig-obj)
    endif()
    add_test(NAME XJPhysicsSettingsTests COMMAND $<TARGET_FILE:XJPhysicsSettingsTests>)
endif()

add_executable(XJPhysicsWorldTests
    ${CMAKE_CURRENT_SOURCE_DIR}/Physics/XJPhysicsWorldTests.cpp
)

target_link_libraries(XJPhysicsWorldTests PRIVATE Core)
target_compile_features(XJPhysicsWorldTests PRIVATE cxx_std_20)

if(MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(XJPhysicsWorldTests PRIVATE -Wa,-mbig-obj)
endif()

add_test(NAME XJPhysicsWorldTests COMMAND $<TARGET_FILE:XJPhysicsWorldTests>)

add_executable(XJPhysicsSystemTests
    ${CMAKE_CURRENT_SOURCE_DIR}/Physics/XJPhysicsSystemTests.cpp
)

target_link_libraries(XJPhysicsSystemTests PRIVATE Core)
target_compile_features(XJPhysicsSystemTests PRIVATE cxx_std_20)

if(MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(XJPhysicsSystemTests PRIVATE -Wa,-mbig-obj)
endif()

add_test(NAME XJPhysicsSystemTests COMMAND $<TARGET_FILE:XJPhysicsSystemTests>)


add_executable(XJPhysicsSerializationTests
    ${CMAKE_CURRENT_SOURCE_DIR}/Physics/XJPhysicsSerializationTests.cpp
)

target_link_libraries(XJPhysicsSerializationTests PRIVATE Core)
target_compile_features(XJPhysicsSerializationTests PRIVATE cxx_std_20)

if(MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(XJPhysicsSerializationTests PRIVATE -Wa,-mbig-obj)
endif()

add_test(NAME XJPhysicsSerializationTests COMMAND $<TARGET_FILE:XJPhysicsSerializationTests>)

# ---------------- 阶段 4：Scheduler / Query / Contact ----------------

add_executable(XJSystemSchedulerPhaseTests
    ${CMAKE_CURRENT_SOURCE_DIR}/ECS/XJSystemSchedulerPhaseTests.cpp
)

target_link_libraries(XJSystemSchedulerPhaseTests PRIVATE Core)
target_compile_features(XJSystemSchedulerPhaseTests PRIVATE cxx_std_20)

if(MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(XJSystemSchedulerPhaseTests PRIVATE -Wa,-mbig-obj)
endif()

add_test(NAME XJSystemSchedulerPhaseTests COMMAND $<TARGET_FILE:XJSystemSchedulerPhaseTests>)

add_executable(XJPhysicsQueryTests
    ${CMAKE_CURRENT_SOURCE_DIR}/Physics/XJPhysicsQueryTests.cpp
)

target_link_libraries(XJPhysicsQueryTests PRIVATE Core)
target_compile_features(XJPhysicsQueryTests PRIVATE cxx_std_20)

if(MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(XJPhysicsQueryTests PRIVATE -Wa,-mbig-obj)
endif()

add_test(NAME XJPhysicsQueryTests COMMAND $<TARGET_FILE:XJPhysicsQueryTests>)

add_executable(XJPhysicsContactTests
    ${CMAKE_CURRENT_SOURCE_DIR}/Physics/XJPhysicsContactTests.cpp
)

target_link_libraries(XJPhysicsContactTests PRIVATE Core)
target_compile_features(XJPhysicsContactTests PRIVATE cxx_std_20)

if(MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(XJPhysicsContactTests PRIVATE -Wa,-mbig-obj)
endif()

add_test(NAME XJPhysicsContactTests COMMAND $<TARGET_FILE:XJPhysicsContactTests>)


add_executable(XJGltfImporterTests Asset/XJGltfImporterTests.cpp)
target_link_libraries(XJGltfImporterTests PRIVATE Core)
target_compile_features(XJGltfImporterTests PRIVATE cxx_std_20)
if(MINGW AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(XJGltfImporterTests PRIVATE -Wa,-mbig-obj)
endif()
add_test(NAME XJGltfImporterTests COMMAND $<TARGET_FILE:XJGltfImporterTests> "${PROJECT_SOURCE_DIR}/Resource")
