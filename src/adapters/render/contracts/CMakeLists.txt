# Existing GA render contracts; no Qt discovery or backend implementation.
include("${CMAKE_CURRENT_SOURCE_DIR}/source.cmake")
add_library(gaRenderCore INTERFACE)
add_library(GeometryArtist::RenderCore ALIAS gaRenderCore)
add_library(GeometryArtist::RenderContracts ALIAS gaRenderCore)
target_compile_features(gaRenderCore INTERFACE cxx_std_20)
target_include_directories(gaRenderCore INTERFACE
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../include>"
    "$<INSTALL_INTERFACE:include>")
target_link_libraries(gaRenderCore INTERFACE GeometryArtist::Foundation)
target_sources(gaRenderCore INTERFACE ${GA_RENDER_PUBLIC_HEADERS})
