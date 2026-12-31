cmake_minimum_required(VERSION 3.20)
project(BinaxEngine VERSION 1.0.0 LANGUAGES CXX C RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if (MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")
endif()

set(THIRDPARTY_DIR ${CMAKE_CURRENT_SOURCE_DIR}/thirdparty)

# >>> ASSIMP — пути к прекомпилированному assimp из thirdparty/assimp
set(ASSIMP_DIR     ${THIRDPARTY_DIR}/assimp)
set(ASSIMP_INCLUDE ${ASSIMP_DIR}/include)
set(ASSIMP_LIBRARY ${ASSIMP_DIR}/lib/assimp-vc143-mt.lib)
set(ASSIMP_DLL     ${ASSIMP_DIR}/bin/assimp-vc143-mt.dll)

if (NOT EXISTS ${ASSIMP_LIBRARY})
    message(FATAL_ERROR "Assimp lib not found at ${ASSIMP_LIBRARY}")
endif()
if (NOT EXISTS ${ASSIMP_INCLUDE}/assimp/scene.h)
    message(FATAL_ERROR "Assimp headers not found at ${ASSIMP_INCLUDE}/assimp")
endif()
# <<< ASSIMP

# >>> JOLT — пути к прекомпилированному Jolt из thirdparty/jolt
set(JOLT_DIR     ${THIRDPARTY_DIR}/jolt)
set(JOLT_INCLUDE ${JOLT_DIR})
set(JOLT_LIBRARY ${JOLT_DIR}/build-jolt/Release/Jolt.lib)
set(JOLT_DLL     ${JOLT_DIR}/build-jolt/Release/Jolt.dll)

if (NOT EXISTS ${JOLT_LIBRARY})
    message(FATAL_ERROR "Jolt lib not found at ${JOLT_LIBRARY}")
endif()
if (NOT EXISTS ${JOLT_DLL})
    message(FATAL_ERROR "Jolt dll not found at ${JOLT_DLL}")
endif()
if (NOT EXISTS ${JOLT_INCLUDE}/Jolt/Jolt.h)
    message(FATAL_ERROR "Jolt headers not found at ${JOLT_INCLUDE}/Jolt")
endif()
# <<< JOLT

# >>> LUA & SOL2 — исходники Lua 5.4.7 и заголовки sol2
set(LUA_DIR      ${THIRDPARTY_DIR}/lua/src)
set(SOL2_INCLUDE ${THIRDPARTY_DIR}/sol2/include)

if (NOT EXISTS ${LUA_DIR}/lua.h)
    message(FATAL_ERROR "Lua headers not found at ${LUA_DIR}/lua.h")
endif()
if (NOT EXISTS ${SOL2_INCLUDE}/sol/sol.hpp)
    message(FATAL_ERROR "sol2 headers not found at ${SOL2_INCLUDE}/sol/sol.hpp")
endif()

file(GLOB LUA_SOURCES CONFIGURE_DEPENDS "${LUA_DIR}/*.c")
list(REMOVE_ITEM LUA_SOURCES
    "${LUA_DIR}/lua.c"
    "${LUA_DIR}/luac.c"
)

add_library(lua_static STATIC ${LUA_SOURCES})
target_include_directories(lua_static PUBLIC ${LUA_DIR})
# Keep the static Lua archive out of the editor's runtime output directory.
set_target_properties(lua_static PROPERTIES
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
)
if (WIN32)
    target_compile_definitions(lua_static PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
# <<< LUA & SOL2

set(SOURCES
    src/main.cpp
    src/Assets/AssetMeta.cpp
    src/Assets/AssetProject.cpp
    src/Assets/ImportCache.cpp
    src/Assets/AssetSystem.cpp
    src/Assets/AssetSystemSelfTest.cpp
    src/Core/Input.cpp
    src/Input/InputActionMap.cpp
    src/Input/InputActions.cpp
    src/Core/Timer.cpp
    src/Core/Window.cpp
    src/Core/JobSystem.cpp
    src/Utils/Log.cpp
    src/Renderer/DeferredRenderer.cpp
    src/Renderer/Framebuffer.cpp
    src/Renderer/GBuffer.cpp
    src/Renderer/Mesh.cpp
    src/Renderer/MeshLibrary.cpp
    src/Renderer/MaterialLibrary.cpp
    src/Renderer/InstanceBuffer.cpp
    src/Renderer/Shader.cpp
    src/Renderer/Texture.cpp
    src/Renderer/AssetRegistry.cpp
    src/Renderer/Cubemap.cpp
    src/Renderer/im_anim.cpp
    src/Renderer/MeshImporter.cpp
    src/Renderer/LightingSettings.cpp
    src/Renderer/ShadowMap.cpp
    src/Renderer/ShadowCubemap.cpp
    src/Renderer/ReflectionProbeLibrary.cpp
    src/Renderer/Skeleton.cpp
    src/Renderer/AnimationClip.cpp
    src/Renderer/BonePaletteBuffer.cpp
    src/Animation/AnimatorController.cpp
    src/Animation/AnimatorRuntime.cpp
    src/Animation/AnimatorControllerSelfTest.cpp
    src/Editor/EditorUI.cpp
    src/Editor/AssetPipelinePanel.cpp
    src/Editor/AssetBrowser.cpp
    src/Editor/MaterialPreview.cpp
    src/Editor/EditorCamera.cpp
    src/Editor/Viewport.cpp
    src/Editor/PropertyWidgets.cpp
    src/Editor/TextEditor.cpp
    src/Editor/ShaderEditor.cpp
    src/Editor/Console.cpp
    src/Serialization/SceneSerializer.cpp
    src/Serialization/PropertySerializer.cpp
    src/Serialization/MaterialSerializer.cpp
    src/Serialization/PostProcessSerializer.cpp
    src/Serialization/MeshCache.cpp
    src/Serialization/AudioReverbSerializer.cpp
    src/Prefab/PrefabAsset.cpp
    src/Prefab/PrefabSelfTest.cpp
    src/Prefab/PrefabSerializer.cpp
    src/Prefab/PrefabSystem.cpp
    src/Particles/ParticleSystem.cpp
    src/LOD/LodAsset.cpp
    src/LOD/LodGenerator.cpp
    src/LOD/LodLibrary.cpp
    src/Reflect/Reflection.cpp
    src/Reflect/ComponentRegistry.cpp
    src/Reflect/EngineReflection.cpp
    src/Physics/PhysicsWorld.cpp
    src/Physics/PhysicsLayerSettings.cpp
    src/Physics/PhysicsShapeFactory.cpp
    src/Physics/PhysicsSelfTest.cpp
    src/Physics/RagdollSystem.cpp
    src/Audio/MiniAudioImpl.cpp
    src/Audio/AudioEngine.cpp
    src/Audio/AudioReverbLibrary.cpp
    src/Scripting/ScriptEngine.cpp
    src/Scripting/ScriptBindings.cpp
    src/Scripting/ScriptSystem.cpp
    src/Project/ProjectLayout.cpp
    src/Project/ProjectManager.cpp
    src/Project/ProjectMigration.cpp
    src/Project/ProjectBrowser.cpp
    src/Utils/PlatformDialogs.cpp

    ${THIRDPARTY_DIR}/glad/src/glad.c
    ${THIRDPARTY_DIR}/imgui/imgui.cpp
    ${THIRDPARTY_DIR}/imgui/imgui_draw.cpp
    ${THIRDPARTY_DIR}/imgui/imgui_tables.cpp
    ${THIRDPARTY_DIR}/imgui/imgui_widgets.cpp
    ${THIRDPARTY_DIR}/imgui/ImGuizmo.cpp
    ${THIRDPARTY_DIR}/imgui/imgui_impl_glfw.cpp
    ${THIRDPARTY_DIR}/imgui/imgui_impl_opengl3.cpp
    ${THIRDPARTY_DIR}/meshoptimizer/allocator.cpp
    ${THIRDPARTY_DIR}/meshoptimizer/simplifier.cpp
    ${THIRDPARTY_DIR}/meshoptimizer/vcacheoptimizer.cpp
    ${THIRDPARTY_DIR}/meshoptimizer/vfetchoptimizer.cpp
)

if (WIN32)
    set(ICON_FILE_ABSOLUTE "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/binax.ico")
    if (EXISTS "${ICON_FILE_ABSOLUTE}")
        file(TO_CMAKE_PATH "${ICON_FILE_ABSOLUTE}" BINAX_ICON_PATH)
        set(BINAX_ICON_RESOURCE "IDI_ICON1 ICON \"${BINAX_ICON_PATH}\"")
    else()
        message(WARNING "Icon not found at ${ICON_FILE_ABSOLUTE} — .exe will use default icon")
        set(BINAX_ICON_RESOURCE "// No icon: resources/icons/binax.ico is missing")
    endif()

    configure_file(
        ${CMAKE_CURRENT_SOURCE_DIR}/src/version.rc.in
        ${CMAKE_CURRENT_BINARY_DIR}/version.rc
        @ONLY
    )
    list(APPEND SOURCES ${CMAKE_CURRENT_BINARY_DIR}/version.rc)
endif()

add_executable(${PROJECT_NAME} ${SOURCES})

if (WIN32)
    # The editor is a GUI application: do not open a cmd console on launch.
    # Self-tests still run from a terminal; Windows keeps their standard streams.
    set_target_properties(${PROJECT_NAME} PROPERTIES WIN32_EXECUTABLE TRUE)
endif()

target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${THIRDPARTY_DIR}
    ${THIRDPARTY_DIR}/entt
    ${THIRDPARTY_DIR}/glad/include
    ${THIRDPARTY_DIR}/glfw/include
    ${THIRDPARTY_DIR}/glm
    ${THIRDPARTY_DIR}/imgui
    ${THIRDPARTY_DIR}/nlohmann
    ${THIRDPARTY_DIR}/spdlog
    ${THIRDPARTY_DIR}/stb
    ${THIRDPARTY_DIR}/meshoptimizer
    ${ASSIMP_INCLUDE}          # >>> ASSIMP
    ${JOLT_INCLUDE}            # >>> JOLT
    ${LUA_DIR}                 # >>> LUA
    ${SOL2_INCLUDE}            # >>> SOL2
)

target_compile_definitions(${PROJECT_NAME} PRIVATE
    IMGUI_IMPL_OPENGL_LOADER_GLAD
    JPH_SHARED_LIBRARY
    JPH_DEBUG_RENDERER
    JPH_PROFILE_ENABLED
    JPH_FLOATING_POINT_EXCEPTIONS_ENABLED
    JPH_OBJECT_STREAM
    JPH_OBJECT_LAYER_BITS=16
    SOL_ALL_SAFETIES_ON=1
)

if (WIN32)
    target_compile_definitions(${PROJECT_NAME} PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(${PROJECT_NAME} PRIVATE /utf-8)
    target_link_libraries(${PROJECT_NAME} comdlg32 shell32 ole32)
endif()

set(GLFW_LIB_DIR ${THIRDPARTY_DIR}/glfw/lib-vc2022)
set(GLFW_LIBRARY ${GLFW_LIB_DIR}/glfw3_mt.lib)

if (NOT EXISTS ${GLFW_LIBRARY})
    message(WARNING "GLFW static library not found at ${GLFW_LIBRARY}. Make sure the path is correct.")
endif()

find_package(OpenGL REQUIRED)

target_link_libraries(${PROJECT_NAME}
    ${GLFW_LIBRARY}
    ${OPENGL_LIBRARIES}
    ${ASSIMP_LIBRARY}          # >>> ASSIMP
    ${JOLT_LIBRARY}            # >>> JOLT
    lua_static                 # >>> LUA
)

# >>> ASSIMP — копировать DLL рядом с BinaxEngine.exe
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${ASSIMP_DLL}
        $<TARGET_FILE_DIR:${PROJECT_NAME}>
    COMMENT "Copying assimp-vc143-mt.dll to output directory"
)
# <<< ASSIMP

# >>> JOLT — копировать DLL рядом с BinaxEngine.exe
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${JOLT_DLL}
        $<TARGET_FILE_DIR:${PROJECT_NAME}>
    COMMENT "Copying Jolt.dll to output directory"
)
# <<< JOLT

if (EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/shaders)
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/shaders
            $<TARGET_FILE_DIR:${PROJECT_NAME}>/shaders
        COMMENT "Copying shaders to output directory"
    )
else()
    message(WARNING "shaders/ not found next to CMakeLists.txt — runtime will fail to load GLSL")
endif()

if (EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/resources)
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/resources
            $<TARGET_FILE_DIR:${PROJECT_NAME}>/resources
        COMMENT "Copying engine resources to output directory"
    )
endif()

if (EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/templates)
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/templates
            $<TARGET_FILE_DIR:${PROJECT_NAME}>/templates
        COMMENT "Copying project templates to output directory"
    )
else()
    message(WARNING "templates/ not found next to CMakeLists.txt — Create Project will have no templates")
endif()

if(MSVC)
    if (MSVC_VERSION LESS 1940)
        message(FATAL_ERROR
            "BinaxEngine requires MSVC 19.40+ (Visual Studio 2022 17.10+). "
            "Current toolset: ${MSVC_VERSION}. Select a newer toolset, e.g. "
            "MSBuild /p:VCToolsVersion=14.44.35207 or "
            "Project Properties -> General -> Platform Toolset.")
    endif()

    get_filename_component(_binax_toolset "${CMAKE_CXX_COMPILER}" DIRECTORY)
    get_filename_component(_binax_toolset "${_binax_toolset}" DIRECTORY)
    get_filename_component(_binax_toolset "${_binax_toolset}" DIRECTORY)
    get_filename_component(_binax_toolset "${_binax_toolset}" DIRECTORY)
    get_filename_component(_binax_toolset_version "${_binax_toolset}" NAME)
    if (_binax_toolset_version MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
        set_property(TARGET ${PROJECT_NAME} PROPERTY
                     VS_GLOBAL_VCToolsVersion "${_binax_toolset_version}")
        message(STATUS "MSVC toolset pinned to ${_binax_toolset_version}")
    else()
        message(WARNING "Could not derive MSVC toolset version from "
                        "${CMAKE_CXX_COMPILER}; build may pick a different toolset")
    endif()

    string(REPLACE "/GR" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /GR-")

    foreach(flag_var
            CMAKE_C_FLAGS_RELEASE CMAKE_CXX_FLAGS_RELEASE
            CMAKE_C_FLAGS_MINSIZEREL CMAKE_CXX_FLAGS_MINSIZEREL)
        string(REPLACE "/Zi" "" ${flag_var} "${${flag_var}}")
        string(REPLACE "/ZI" "" ${flag_var} "${${flag_var}}")
    endforeach()

    set(RE_COMPILER_FLAGS "/O2 /Oi /Ot /Oy /Gw /Gy /GS-")
    set(CMAKE_C_FLAGS_RELEASE "${CMAKE_C_FLAGS_RELEASE} ${RE_COMPILER_FLAGS}")
    set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} ${RE_COMPILER_FLAGS}")

    set(RE_LINKER_FLAGS "/DEBUG:NONE /OPT:REF /OPT:ICF /MANIFEST:NO")
    set(CMAKE_EXE_LINKER_FLAGS_RELEASE "${CMAKE_EXE_LINKER_FLAGS_RELEASE} ${RE_LINKER_FLAGS}")

    target_compile_options(${PROJECT_NAME} PRIVATE
        /wd4005
        /bigobj
        /MP
    )
endif()
