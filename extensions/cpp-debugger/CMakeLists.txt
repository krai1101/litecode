set(CPP_DEBUGGER_ARCH "${CMAKE_SYSTEM_PROCESSOR}")
if(CPP_DEBUGGER_ARCH MATCHES "^(AMD64|amd64|x86_64)$")
    set(CPP_DEBUGGER_ARCH x86_64)
elseif(CPP_DEBUGGER_ARCH MATCHES "^(ARM64|arm64|aarch64)$")
    set(CPP_DEBUGGER_ARCH arm64)
endif()

configure_file(extension.json.in extension.json @ONLY)
add_library(litecode_cpp_debugger_extension MODULE CppDebuggerExtension.cpp)
set_source_files_properties(CppDebuggerExtension.cpp PROPERTIES
    OBJECT_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/extension.json")
target_include_directories(litecode_cpp_debugger_extension PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(litecode_cpp_debugger_extension PRIVATE LiteCode::ExtensionSDK litecode_project_options)

set(package "${CMAKE_BINARY_DIR}/extension-packages/cpp-debugger")
set_target_properties(litecode_cpp_debugger_extension PROPERTIES
    LIBRARY_OUTPUT_DIRECTORY "${package}" RUNTIME_OUTPUT_DIRECTORY "${package}")
configure_file(cpp-debugger.svg "${package}/cpp-debugger.svg" COPYONLY)
configure_file(README.md "${package}/README.md" COPYONLY)
configure_file("${PROJECT_SOURCE_DIR}/LICENSE" "${package}/LICENSE" COPYONLY)
install(DIRECTORY "${package}/" DESTINATION "${LITECODE_BUNDLED_EXTENSIONS_DIR}/cpp-debugger"
        USE_SOURCE_PERMISSIONS)
