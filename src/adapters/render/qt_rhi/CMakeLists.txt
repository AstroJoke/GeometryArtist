# Consume the display-frame contract explicitly composed by the host.
include("${CMAKE_CURRENT_SOURCE_DIR}/source.cmake")
find_package(Qt6 6.7 REQUIRED COMPONENTS Widgets ShaderTools)
# Older Qt 6 SDKs expose GuiPrivate through Gui; newer ones have a separate package.
if(NOT TARGET Qt6::GuiPrivate)
    find_package(Qt6 REQUIRED COMPONENTS GuiPrivate)
endif()
add_library(gaQtRhiMeshRender STATIC ${GA_QT_RHI_SOURCES} ${GA_QT_RHI_PUBLIC_HEADERS} ${GA_QT_RHI_PRIVATE_HEADERS})
add_library(GeometryArtist::QtRhiMeshRender ALIAS gaQtRhiMeshRender)
add_library(GA::QtRhiMeshRender ALIAS gaQtRhiMeshRender)
add_library(GA::MeshRender ALIAS gaQtRhiMeshRender) # Compatibility with existing hosts.
target_link_libraries(gaQtRhiMeshRender PUBLIC GeometryArtist::MeshRenderContracts Qt6::Widgets PRIVATE Qt6::GuiPrivate)
target_include_directories(gaQtRhiMeshRender PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
set_target_properties(gaQtRhiMeshRender PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE ON
    CXX_EXTENSIONS OFF AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
if(MSVC)
    target_compile_options(gaQtRhiMeshRender PRIVATE /utf-8)
endif()

# Hosts can supply standard GLSL; stable resource names isolate backend loading.
set(GA_MESH_VERTEX_SHADER "${CMAKE_CURRENT_SOURCE_DIR}/shaders/ga_mesh.vert"
    CACHE FILEPATH "Vertex GLSL matching the GA mesh shader contract")
set(GA_MESH_FRAGMENT_SHADER "${CMAKE_CURRENT_SOURCE_DIR}/shaders/ga_mesh.frag"
    CACHE FILEPATH "Fragment GLSL matching the GA mesh shader contract")
set(ga_shader_dir "${CMAKE_CURRENT_BINARY_DIR}/ga_mesh_shaders")
file(MAKE_DIRECTORY "${ga_shader_dir}")
configure_file("${GA_MESH_VERTEX_SHADER}" "${ga_shader_dir}/ga_mesh.vert" COPYONLY)
configure_file("${GA_MESH_FRAGMENT_SHADER}" "${ga_shader_dir}/ga_mesh.frag" COPYONLY)
qt_add_shaders(gaQtRhiMeshRender ga_mesh_shaders
    PREFIX "/ga/render" BASE "${ga_shader_dir}"
    GLSL "120,150,330,100es,300es" HLSL 50 MSL 12
    FILES "${ga_shader_dir}/ga_mesh.vert" "${ga_shader_dir}/ga_mesh.frag")
if(BUILD_TESTING)
    add_executable(gaQtRhiMeshRenderTests ${GA_MESH_RENDER_SMOKE_SOURCES})
    target_link_libraries(gaQtRhiMeshRenderTests PRIVATE GeometryArtist::QtRhiMeshRender)
    set_target_properties(gaQtRhiMeshRenderTests PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
        CXX_EXTENSIONS OFF AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    # GPU smoke tests must be explicitly run in a desktop session for each backend.
    add_test(NAME ga_mesh_render_contracts COMMAND gaQtRhiMeshRenderTests contracts)
    set_tests_properties(ga_mesh_render_contracts PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
endif()

# Custom shaders may depend on original vertex indices.
if(GA_MESH_VERTEX_SHADER STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}/shaders/ga_mesh.vert"
   AND GA_MESH_FRAGMENT_SHADER STREQUAL "${CMAKE_CURRENT_SOURCE_DIR}/shaders/ga_mesh.frag")
    target_compile_definitions(gaQtRhiMeshRender PRIVATE GA_MESH_BUILTIN_SHADERS)
endif()
if(BUILD_TESTING)
    add_executable(gaMeshBatchCacheTests ${GA_MESH_BATCH_TEST_SOURCES})
    target_include_directories(gaMeshBatchCacheTests PRIVATE src)
    target_link_libraries(gaMeshBatchCacheTests PRIVATE GeometryArtist::MeshRenderContracts)
    set_target_properties(gaMeshBatchCacheTests PROPERTIES CXX_EXTENSIONS OFF AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    add_test(NAME ga_mesh_batch_cache COMMAND gaMeshBatchCacheTests)
endif()
