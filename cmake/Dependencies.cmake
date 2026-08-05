include(FetchContent)

function(cellsim_configure_test_dependencies)
  find_package(GTest 1.17.0 QUIET)
  if(GTest_FOUND)
    return()
  endif()

  if(NOT CELLSIM_FETCH_DEPENDENCIES)
    message(FATAL_ERROR "GoogleTest 1.17.0 was not found and dependency fetching is disabled")
  endif()

  set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
  FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.17.0
    GIT_SHALLOW TRUE
  )
  FetchContent_MakeAvailable(googletest)
endfunction()

function(cellsim_configure_json_dependency)
  find_package(nlohmann_json 3.12.0 QUIET)
  if(nlohmann_json_FOUND)
    return()
  endif()

  if(NOT CELLSIM_FETCH_DEPENDENCIES)
    message(FATAL_ERROR "nlohmann/json 3.12.0 was not found and dependency fetching is disabled")
  endif()

  FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.12.0
    GIT_SHALLOW TRUE
  )
  FetchContent_MakeAvailable(nlohmann_json)
endfunction()

function(cellsim_configure_graphics_dependency)
  find_package(SFML 3.1 QUIET COMPONENTS Graphics Window System)
  if(SFML_FOUND)
    return()
  endif()

  if(NOT CELLSIM_FETCH_DEPENDENCIES)
    message(FATAL_ERROR "SFML 3.1.0 was not found and dependency fetching is disabled")
  endif()

  set(SFML_BUILD_AUDIO OFF CACHE BOOL "" FORCE)
  set(SFML_BUILD_NETWORK OFF CACHE BOOL "" FORCE)
  set(SFML_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(SFML_BUILD_DOC OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(
    sfml
    GIT_REPOSITORY https://github.com/SFML/SFML.git
    GIT_TAG 3.1.0
    GIT_SHALLOW TRUE
  )
  FetchContent_MakeAvailable(sfml)

  # SFML's FindUDev module exports /usr/include as an explicit system include.
  # Some recent CMake/GCC combinations then place it incorrectly for the
  # standard library's #include_next lookups, hiding headers such as math.h and
  # stdlib.h. UDev's headers already live on the compiler's default search path,
  # so the explicit usage requirement is unnecessary.
  if(TARGET UDev::UDev)
    set_property(TARGET UDev::UDev PROPERTY INTERFACE_INCLUDE_DIRECTORIES "")
  endif()
endfunction()
