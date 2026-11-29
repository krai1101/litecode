set(MARKDOWN_ARCH "${CMAKE_SYSTEM_PROCESSOR}")
if(MARKDOWN_ARCH MATCHES "^(AMD64|amd64|x86_64)$")
    set(MARKDOWN_ARCH x86_64)
elseif(MARKDOWN_ARCH MATCHES "^(ARM64|arm64|aarch64)$")
    set(MARKDOWN_ARCH arm64)
endif()

configure_file(extension.json.in extension.json @ONLY)
add_library(litecode_markdown_extension MODULE MarkdownExtension.cpp)
set_source_files_properties(MarkdownExtension.cpp PROPERTIES
    OBJECT_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/extension.json")
target_include_directories(litecode_markdown_extension PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(litecode_markdown_extension PRIVATE LiteCode::ExtensionSDK litecode_project_options)

set(package "${CMAKE_BINARY_DIR}/extension-packages/markdown")
set_target_properties(litecode_markdown_extension PROPERTIES
    LIBRARY_OUTPUT_DIRECTORY "${package}" RUNTIME_OUTPUT_DIRECTORY "${package}")
configure_file(markdown.svg "${package}/markdown.svg" COPYONLY)
configure_file(README.md "${package}/README.md" COPYONLY)
configure_file("${PROJECT_SOURCE_DIR}/LICENSE" "${package}/LICENSE" COPYONLY)
install(DIRECTORY "${package}/" DESTINATION "${LITECODE_BUNDLED_EXTENSIONS_DIR}/markdown"
        USE_SOURCE_PERMISSIONS)
