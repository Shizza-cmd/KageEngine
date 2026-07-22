cmake_minimum_required(VERSION 3.20)
project(kage VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(KageCompiler)

add_library(kage_core STATIC
  src/core/alloc.c
  src/core/log.c
  src/core/event.c
  src/core/plugin.c
  src/core/api.c
)
target_include_directories(kage_core PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/include
)
kage_set_c_warnings(kage_core)
set_target_properties(kage_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(kage_core PUBLIC ${CMAKE_DL_LIBS})

add_executable(kage_host src/host/main.cpp)
target_link_libraries(kage_host PRIVATE kage_core)
kage_set_cxx_warnings(kage_host)

add_library(kage_sample_plugin MODULE plugins/sample/sample_plugin.c)
target_include_directories(kage_sample_plugin PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/include
)
# Плагин линкуется только к заголовкам; символы ядра приходят через kage_api.
kage_set_c_warnings(kage_sample_plugin)
set_target_properties(kage_sample_plugin PROPERTIES
  PREFIX ""
  OUTPUT_NAME "kage_sample_plugin"
  LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins"
  C_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN ON
)

enable_testing()

function(kage_add_test name src)
  add_executable(${name} ${src})
  target_link_libraries(${name} PRIVATE kage_core)
  kage_set_c_warnings(${name})
  add_test(NAME ${name} COMMAND ${name})
endfunction()

kage_add_test(test_alloc tests/test_alloc.c)
kage_add_test(test_event tests/test_event.c)
kage_add_test(test_plugin tests/test_plugin.c)
kage_add_test(test_rhi_include tests/test_rhi_include.c)
