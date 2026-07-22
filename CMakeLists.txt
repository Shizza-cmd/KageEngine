cmake_minimum_required(VERSION 3.20)
project(kage VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(KAGE_WITH_VULKAN "Build Vulkan RHI plugin and related tests" ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(KageCompiler)

# SDL3: системный пакет, иначе FetchContent.
find_package(SDL3 CONFIG QUIET)
if(NOT SDL3_FOUND)
  include(FetchContent)
  set(SDL_SHARED ON CACHE BOOL "" FORCE)
  set(SDL_STATIC OFF CACHE BOOL "" FORCE)
  set(SDL_TEST OFF CACHE BOOL "" FORCE)
  set(SDL_TESTS OFF CACHE BOOL "" FORCE)
  set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(
    SDL3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG release-3.2.10
    GIT_SHALLOW TRUE
  )
  FetchContent_MakeAvailable(SDL3)
endif()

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

add_library(kage_host_window STATIC src/host/window_sdl.c)
target_include_directories(kage_host_window PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/src/host
)
target_link_libraries(kage_host_window PUBLIC SDL3::SDL3)
kage_set_c_warnings(kage_host_window)
set_target_properties(kage_host_window PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_executable(kage_host src/host/main.cpp)
target_link_libraries(kage_host PRIVATE kage_core kage_host_window)
kage_set_cxx_warnings(kage_host)

function(kage_add_plugin name)
  add_library(${name} MODULE ${ARGN})
  target_include_directories(${name} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
  )
  kage_set_c_warnings(${name})
  set_target_properties(${name} PROPERTIES
    PREFIX ""
    OUTPUT_NAME "${name}"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins"
    C_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
  )
endfunction()

kage_add_plugin(kage_sample_plugin plugins/sample/sample_plugin.c)
kage_add_plugin(kage_rhi_null plugins/rhi_null/rhi_null.c)

set(KAGE_VULKAN_AVAILABLE OFF)
if(KAGE_WITH_VULKAN)
  find_package(Vulkan QUIET)
  if(Vulkan_FOUND)
    set(KAGE_VULKAN_AVAILABLE ON)
    kage_add_plugin(kage_rhi_vulkan plugins/rhi_vulkan/rhi_vulkan.c)
    target_link_libraries(kage_rhi_vulkan PRIVATE Vulkan::Vulkan SDL3::SDL3)
    # Плагин вызывает SDL_Vulkan_*; PIC уже через MODULE.
  else()
    message(WARNING "KAGE_WITH_VULKAN=ON, but Vulkan SDK not found; plugin skipped")
  endif()
endif()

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

add_executable(test_rhi_null
  tests/test_rhi_null.c
  plugins/rhi_null/rhi_null.c
)
target_include_directories(test_rhi_null PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(test_rhi_null PRIVATE kage_core)
kage_set_c_warnings(test_rhi_null)
add_test(NAME test_rhi_null COMMAND test_rhi_null)

if(KAGE_VULKAN_AVAILABLE)
  add_executable(test_rhi_vulkan
    tests/test_rhi_vulkan.c
    plugins/rhi_vulkan/rhi_vulkan.c
  )
  target_include_directories(test_rhi_vulkan PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
  )
  target_link_libraries(test_rhi_vulkan PRIVATE kage_core Vulkan::Vulkan SDL3::SDL3)
  kage_set_c_warnings(test_rhi_vulkan)
  add_test(NAME test_rhi_vulkan COMMAND test_rhi_vulkan)

  add_executable(test_rhi_vulkan_present
    tests/test_rhi_vulkan_present.c
    plugins/rhi_vulkan/rhi_vulkan.c
  )
  target_include_directories(test_rhi_vulkan_present PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
  )
  target_link_libraries(test_rhi_vulkan_present PRIVATE
    kage_core kage_host_window Vulkan::Vulkan
  )
  kage_set_c_warnings(test_rhi_vulkan_present)

  find_program(KAGE_XVFB_RUN xvfb-run)
  if(KAGE_XVFB_RUN)
    add_test(
      NAME test_rhi_vulkan_present
      COMMAND ${KAGE_XVFB_RUN} -a $<TARGET_FILE:test_rhi_vulkan_present>
    )
  else()
    add_test(NAME test_rhi_vulkan_present COMMAND test_rhi_vulkan_present)
    set_tests_properties(test_rhi_vulkan_present PROPERTIES
      SKIP_RETURN_CODE 77
    )
  endif()
endif()
