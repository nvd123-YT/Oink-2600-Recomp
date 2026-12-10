cmake_minimum_required(VERSION 3.24)
project(GeneratedAtariGame VERSION 1.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(GAME_LAUNCHER_FETCH_SDL3 "Fetch pinned SDL3 if it is not installed" ON)
option(GAME_LAUNCHER_STATIC_SDL "Prefer a statically linked SDL3 dependency" ON)
include(FetchContent)
find_package(SDL3 CONFIG QUIET)
if(NOT SDL3_FOUND)
  if(NOT GAME_LAUNCHER_FETCH_SDL3)
    message(FATAL_ERROR "SDL3 is required. Install SDL3 or enable GAME_LAUNCHER_FETCH_SDL3.")
  endif()
  if(GAME_LAUNCHER_STATIC_SDL)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TESTS OFF CACHE BOOL "" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
  endif()
  FetchContent_Declare(SDL3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG release-3.2.16
    GIT_SHALLOW TRUE
  )
  FetchContent_MakeAvailable(SDL3)
endif()

FetchContent_Declare(imgui
  URL https://github.com/ocornut/imgui/archive/refs/tags/v1.91.8.tar.gz
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(imgui)

add_library(game_imgui STATIC
  ${imgui_SOURCE_DIR}/imgui.cpp
  ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp
  ${imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_sdlrenderer3.cpp
)
target_include_directories(game_imgui PUBLIC
  ${imgui_SOURCE_DIR}
  ${imgui_SOURCE_DIR}/backends
)
target_link_libraries(game_imgui PUBLIC SDL3::SDL3)

# Input policy is shared with other native recompilation launchers. SDL3
# device polling remains in the Oink platform adapter.
add_library(recomp-input-core STATIC
  vendor/recomp-input-core/src/recomp_input.c
  vendor/recomp-input-core/src/effects.c
)
target_include_directories(recomp-input-core PUBLIC
  vendor/recomp-input-core/include
)
target_compile_features(recomp-input-core PUBLIC c_std_99)

file(GLOB_RECURSE GENERATED_GAME_SOURCES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/src/generated/*.cpp"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/*.cpp"
)
if(NOT GENERATED_GAME_SOURCES)
  message(FATAL_ERROR "No generated game/runtime C++ source found under src/generated or src/runtime.")
endif()

add_library(generated-game STATIC ${GENERATED_GAME_SOURCES})
target_include_directories(generated-game PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/include"
  "${CMAKE_CURRENT_SOURCE_DIR}/include/generated"
  "${CMAKE_CURRENT_SOURCE_DIR}/launcher"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/generated"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime"
)

add_executable(game-launcher launcher/launcher_main.cpp)
target_compile_definitions(game-launcher PRIVATE
  GAME_LAUNCHER_PROJECT_NAME="${PROJECT_NAME}"
)
target_link_libraries(game-launcher PRIVATE generated-game game_imgui SDL3::SDL3 recomp-input-core)

include(CTest)
if(BUILD_TESTING)
  add_executable(launcher-preflight-test tests/native_startup.cpp)
  target_link_libraries(launcher-preflight-test PRIVATE generated-game)
  if(MSVC)
    target_compile_options(launcher-preflight-test PRIVATE /UNDEBUG)
  else()
    target_compile_options(launcher-preflight-test PRIVATE -UNDEBUG)
  endif()
  add_test(NAME launcher-preflight COMMAND launcher-preflight-test)

  add_executable(recomp-input-core-contract
    vendor/recomp-input-core/tests/input_test.c
    vendor/recomp-input-core/tests/fake_sdl.c
    vendor/recomp-input-core/tests/oracle/launcher_input.c
  )
  target_include_directories(recomp-input-core-contract PRIVATE
    vendor/recomp-input-core/tests
  )
  target_link_libraries(recomp-input-core-contract PRIVATE recomp-input-core)
  add_test(NAME recomp-input-core-contract COMMAND recomp-input-core-contract)

  add_executable(recomp-input-effects-contract
    vendor/recomp-input-core/tests/effects_test.c
  )
  target_link_libraries(recomp-input-effects-contract PRIVATE recomp-input-core)
  add_test(NAME recomp-input-effects-contract COMMAND recomp-input-effects-contract)
endif()

if(APPLE)
  set_target_properties(game-launcher PROPERTIES
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_GUI_IDENTIFIER "com.generated.atari2600game"
    MACOSX_BUNDLE_BUNDLE_NAME "${PROJECT_NAME}"
  )
endif()

install(TARGETS game-launcher
  BUNDLE DESTINATION .
  RUNTIME DESTINATION bin
)
