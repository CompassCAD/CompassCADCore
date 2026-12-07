# Include from the top-level project when configuring with Emscripten.
if(NOT EMSCRIPTEN)
  message(FATAL_ERROR "The web target requires the Emscripten toolchain")
endif()
add_executable(ccore-wasm ${PROJECT_SOURCE_DIR}/web/bridge.cpp)
target_link_libraries(ccore-wasm PRIVATE CCADCore_core)
target_include_directories(ccore-wasm PRIVATE ${PROJECT_SOURCE_DIR}/include)
set_target_properties(ccore-wasm PROPERTIES SUFFIX ".js")
target_compile_options(ccore-wasm PRIVATE -fexceptions)
target_link_options(ccore-wasm PRIVATE
  -fexceptions
  "-sWASM_ASYNC_COMPILATION=0"
  "-sSINGLE_FILE=1"
  "-sENVIRONMENT=web"
  "-sALLOW_MEMORY_GROWTH=1"
  "-sNO_EXIT_RUNTIME=1"
  "-sEXPORTED_FUNCTIONS=['_malloc','_free']")
