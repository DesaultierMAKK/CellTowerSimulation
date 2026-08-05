cmake_minimum_required(VERSION 3.28)

project(
  cellular_handover_simulator
  VERSION 1.0.0
  DESCRIPTION "Multithreaded cellular handover simulation over POSIX TCP sockets"
  LANGUAGES CXX
)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(CTest)
include(CompilerWarnings)
include(Dependencies)
include(Sanitizers)
include(StaticAnalyzers)

option(CELLSIM_WARNINGS_AS_ERRORS "Treat project warnings as errors" OFF)
option(CELLSIM_ENABLE_GTEST "Build the GoogleTest unit test target" ON)
option(CELLSIM_FETCH_DEPENDENCIES "Fetch pinned dependencies when unavailable" ON)
option(CELLSIM_ENABLE_JSON "Build JSON protocol and scenario support" ON)
option(CELLSIM_ENABLE_GUI "Build the native SFML visualization" ON)
option(CELLSIM_ENABLE_CLANG_TIDY "Run clang-tidy during compilation" OFF)
option(CELLSIM_ENABLE_ASAN "Enable AddressSanitizer" OFF)
option(CELLSIM_ENABLE_UBSAN "Enable UndefinedBehaviorSanitizer" OFF)
option(CELLSIM_ENABLE_TSAN "Enable ThreadSanitizer" OFF)
option(CELLSIM_ENABLE_COVERAGE "Enable GCC/Clang coverage instrumentation" OFF)
option(CELLSIM_ENABLE_GUI_SMOKE_TEST "Register the display-dependent GUI smoke test" OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Threads REQUIRED)

if(CELLSIM_ENABLE_JSON)
  cellsim_configure_json_dependency()
endif()

add_library(cellsim_core
  src/core/error.cpp
  src/core/cli.cpp
  src/core/secure_random.cpp
  src/core/version.cpp
)
add_library(cellsim::core ALIAS cellsim_core)

target_include_directories(
  cellsim_core
  PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:include>"
)
target_link_libraries(cellsim_core PUBLIC Threads::Threads)
target_compile_features(cellsim_core PUBLIC cxx_std_20)
cellsim_set_project_warnings(cellsim_core ${CELLSIM_WARNINGS_AS_ERRORS})
cellsim_enable_sanitizers(cellsim_core)
cellsim_enable_clang_tidy(cellsim_core)

add_library(cellsim_net
  src/net/endpoint.cpp
  src/net/io.cpp
  src/net/socket.cpp
)
add_library(cellsim::net ALIAS cellsim_net)
target_include_directories(
  cellsim_net
  PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:include>"
)
target_link_libraries(cellsim_net PUBLIC cellsim::core)
target_compile_features(cellsim_net PUBLIC cxx_std_20)
cellsim_set_project_warnings(cellsim_net ${CELLSIM_WARNINGS_AS_ERRORS})
cellsim_enable_sanitizers(cellsim_net)
cellsim_enable_clang_tidy(cellsim_net)

add_library(cellsim_protocol src/protocol/frame.cpp)
if(CELLSIM_ENABLE_JSON)
  target_sources(cellsim_protocol PRIVATE src/protocol/message.cpp)
endif()
add_library(cellsim::protocol ALIAS cellsim_protocol)
target_include_directories(
  cellsim_protocol
  PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:include>"
)
target_link_libraries(cellsim_protocol PUBLIC cellsim::net)
if(CELLSIM_ENABLE_JSON)
  target_link_libraries(cellsim_protocol PUBLIC nlohmann_json::nlohmann_json)
endif()
target_compile_features(cellsim_protocol PUBLIC cxx_std_20)
cellsim_set_project_warnings(cellsim_protocol ${CELLSIM_WARNINGS_AS_ERRORS})
cellsim_enable_sanitizers(cellsim_protocol)
cellsim_enable_clang_tidy(cellsim_protocol)

add_library(cellsim_model
  src/model/handover.cpp
  src/model/signal.cpp
  src/model/trajectory.cpp
)
if(CELLSIM_ENABLE_JSON)
  target_sources(cellsim_model PRIVATE src/model/config.cpp)
endif()
add_library(cellsim::model ALIAS cellsim_model)
target_include_directories(
  cellsim_model
  PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:include>"
)
target_link_libraries(cellsim_model PUBLIC cellsim::net)
if(CELLSIM_ENABLE_JSON)
  target_link_libraries(cellsim_model PUBLIC nlohmann_json::nlohmann_json)
endif()
target_compile_features(cellsim_model PUBLIC cxx_std_20)
cellsim_set_project_warnings(cellsim_model ${CELLSIM_WARNINGS_AS_ERRORS})
cellsim_enable_sanitizers(cellsim_model)
cellsim_enable_clang_tidy(cellsim_model)

add_library(cellsim_controller src/controller/state.cpp)
if(CELLSIM_ENABLE_JSON)
  target_sources(
    cellsim_controller
    PRIVATE
      src/controller/client.cpp
      src/controller/server.cpp
  )
endif()
add_library(cellsim::controller ALIAS cellsim_controller)
target_include_directories(
  cellsim_controller
  PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:include>"
)
target_link_libraries(cellsim_controller PUBLIC cellsim::model)
if(CELLSIM_ENABLE_JSON)
  target_link_libraries(cellsim_controller PUBLIC cellsim::protocol)
endif()
target_compile_features(cellsim_controller PUBLIC cxx_std_20)
cellsim_set_project_warnings(cellsim_controller ${CELLSIM_WARNINGS_AS_ERRORS})
cellsim_enable_sanitizers(cellsim_controller)
cellsim_enable_clang_tidy(cellsim_controller)

if(CELLSIM_ENABLE_JSON)
  add_library(cellsim_tower src/tower/server.cpp)
  add_library(cellsim::tower ALIAS cellsim_tower)
  target_include_directories(
    cellsim_tower
    PUBLIC
      "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
      "$<INSTALL_INTERFACE:include>"
  )
  target_link_libraries(cellsim_tower PUBLIC cellsim::controller)
  target_compile_features(cellsim_tower PUBLIC cxx_std_20)
  cellsim_set_project_warnings(cellsim_tower ${CELLSIM_WARNINGS_AS_ERRORS})
  cellsim_enable_sanitizers(cellsim_tower)
  cellsim_enable_clang_tidy(cellsim_tower)

  add_library(cellsim_client src/client/mobile_client.cpp)
  add_library(cellsim::client ALIAS cellsim_client)
  target_include_directories(
    cellsim_client
    PUBLIC
      "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
      "$<INSTALL_INTERFACE:include>"
  )
  target_link_libraries(cellsim_client PUBLIC cellsim::controller)
  target_compile_features(cellsim_client PUBLIC cxx_std_20)
  cellsim_set_project_warnings(cellsim_client ${CELLSIM_WARNINGS_AS_ERRORS})
  cellsim_enable_sanitizers(cellsim_client)
  cellsim_enable_clang_tidy(cellsim_client)

  add_library(
    cellsim_visualization
    src/visualization/presentation.cpp
    src/visualization/snapshot_channel.cpp
    src/visualization/viewport.cpp
  )
  add_library(cellsim::visualization ALIAS cellsim_visualization)
  target_include_directories(
    cellsim_visualization
    PUBLIC
      "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
      "$<INSTALL_INTERFACE:include>"
  )
  target_link_libraries(cellsim_visualization PUBLIC cellsim::core)
  target_compile_features(cellsim_visualization PUBLIC cxx_std_20)
  cellsim_set_project_warnings(cellsim_visualization ${CELLSIM_WARNINGS_AS_ERRORS})
  cellsim_enable_sanitizers(cellsim_visualization)
  cellsim_enable_clang_tidy(cellsim_visualization)

  add_library(cellsim_runner src/runner/simulation_runner.cpp)
  add_library(cellsim::runner ALIAS cellsim_runner)
  target_include_directories(
    cellsim_runner
    PUBLIC
      "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
      "$<INSTALL_INTERFACE:include>"
  )
  target_link_libraries(
    cellsim_runner
    PUBLIC
      cellsim::client
      cellsim::tower
      cellsim::visualization
  )
  target_compile_features(cellsim_runner PUBLIC cxx_std_20)
  cellsim_set_project_warnings(cellsim_runner ${CELLSIM_WARNINGS_AS_ERRORS})
  cellsim_enable_sanitizers(cellsim_runner)
  cellsim_enable_clang_tidy(cellsim_runner)

  if(CELLSIM_ENABLE_GUI)
    cellsim_configure_graphics_dependency()
    add_library(cellsim_visualization_sfml src/visualization/native_renderer.cpp)
    add_library(cellsim::visualization_sfml ALIAS cellsim_visualization_sfml)
    target_include_directories(
      cellsim_visualization_sfml
      PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
        "$<INSTALL_INTERFACE:include>"
    )
    target_link_libraries(
      cellsim_visualization_sfml
      PUBLIC cellsim::visualization SFML::Graphics
    )
    target_compile_features(cellsim_visualization_sfml PUBLIC cxx_std_20)
    cellsim_set_project_warnings(cellsim_visualization_sfml ${CELLSIM_WARNINGS_AS_ERRORS})
    cellsim_enable_sanitizers(cellsim_visualization_sfml)
    cellsim_enable_clang_tidy(cellsim_visualization_sfml)
  endif()
endif()

if(CELLSIM_ENABLE_JSON)
  add_library(cellsim_application src/app/application_cli.cpp)
  add_library(cellsim::application ALIAS cellsim_application)
  target_include_directories(
    cellsim_application
    PUBLIC
      "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
      "$<INSTALL_INTERFACE:include>"
  )
  target_link_libraries(cellsim_application PUBLIC cellsim::runner)
  target_compile_definitions(cellsim_application PUBLIC CELLSIM_HAS_RUNNER=1)
  if(CELLSIM_ENABLE_GUI)
    target_compile_definitions(cellsim_application PUBLIC CELLSIM_HAS_GUI=1)
    target_link_libraries(cellsim_application PUBLIC cellsim::visualization_sfml)
  endif()
  target_compile_features(cellsim_application PUBLIC cxx_std_20)
  cellsim_set_project_warnings(cellsim_application ${CELLSIM_WARNINGS_AS_ERRORS})
  cellsim_enable_sanitizers(cellsim_application)
  cellsim_enable_clang_tidy(cellsim_application)
endif()

add_executable(cell-sim app/main.cpp)
if(CELLSIM_ENABLE_JSON)
  target_compile_definitions(cell-sim PRIVATE CELLSIM_HAS_JSON=1)
  target_link_libraries(cell-sim PRIVATE cellsim::application)
else()
  target_link_libraries(cell-sim PRIVATE cellsim::core)
endif()
cellsim_set_project_warnings(cell-sim ${CELLSIM_WARNINGS_AS_ERRORS})
cellsim_enable_sanitizers(cell-sim)
cellsim_enable_clang_tidy(cell-sim)

if(CELLSIM_ENABLE_JSON)
  add_library(cellsim_classic src/classic/simulation.cpp)
  add_library(cellsim::classic ALIAS cellsim_classic)
  target_include_directories(
    cellsim_classic
    PUBLIC
      "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
      "$<INSTALL_INTERFACE:include>"
  )
  target_link_libraries(
    cellsim_classic
    PUBLIC
      cellsim::protocol
      cellsim::visualization
  )
  if(CELLSIM_ENABLE_GUI)
    target_compile_definitions(cellsim_classic PRIVATE CELLSIM_CLASSIC_HAS_GUI=1)
    target_link_libraries(cellsim_classic PUBLIC cellsim::visualization_sfml)
  endif()
  target_compile_features(cellsim_classic PUBLIC cxx_std_20)
  cellsim_set_project_warnings(cellsim_classic ${CELLSIM_WARNINGS_AS_ERRORS})
  cellsim_enable_sanitizers(cellsim_classic)
  cellsim_enable_clang_tidy(cellsim_classic)

  foreach(classic_target IN ITEMS simulator vehicle generator stop)
    add_executable(${classic_target} "app/classic_${classic_target}.cpp")
    target_link_libraries(${classic_target} PRIVATE cellsim::classic)
    cellsim_set_project_warnings(${classic_target} ${CELLSIM_WARNINGS_AS_ERRORS})
    cellsim_enable_sanitizers(${classic_target})
    cellsim_enable_clang_tidy(${classic_target})
  endforeach()
endif()

if(BUILD_TESTING)
  add_executable(cellsim_phase0_smoke tests/smoke/phase0_smoke.cpp)
  target_link_libraries(cellsim_phase0_smoke PRIVATE cellsim::core)
  cellsim_set_project_warnings(cellsim_phase0_smoke ${CELLSIM_WARNINGS_AS_ERRORS})
  cellsim_enable_sanitizers(cellsim_phase0_smoke)
  add_test(NAME phase0.smoke COMMAND cellsim_phase0_smoke)
  set_tests_properties(phase0.smoke PROPERTIES LABELS "smoke")

  add_executable(cellsim_phase1_network_smoke tests/smoke/phase1_network_smoke.cpp)
  target_link_libraries(cellsim_phase1_network_smoke PRIVATE cellsim::protocol)
  cellsim_set_project_warnings(
    cellsim_phase1_network_smoke
    ${CELLSIM_WARNINGS_AS_ERRORS}
  )
  cellsim_enable_sanitizers(cellsim_phase1_network_smoke)
  add_test(NAME phase1.network_smoke COMMAND cellsim_phase1_network_smoke)
  set_tests_properties(phase1.network_smoke PROPERTIES LABELS "smoke;integration")

  if(CELLSIM_ENABLE_JSON)
    add_executable(cellsim_phase2_model_smoke tests/smoke/phase2_model_smoke.cpp)
    target_link_libraries(
      cellsim_phase2_model_smoke
      PRIVATE
        cellsim::model
        cellsim::protocol
        cellsim::application
    )
    cellsim_set_project_warnings(
      cellsim_phase2_model_smoke
      ${CELLSIM_WARNINGS_AS_ERRORS}
    )
    cellsim_enable_sanitizers(cellsim_phase2_model_smoke)
    add_test(
      NAME phase2.model_smoke
      COMMAND cellsim_phase2_model_smoke "${CMAKE_CURRENT_SOURCE_DIR}"
    )
    set_tests_properties(phase2.model_smoke PROPERTIES LABELS "smoke;unit")

    add_executable(cellsim_phase3_controller_smoke tests/smoke/phase3_controller_smoke.cpp)
    target_link_libraries(cellsim_phase3_controller_smoke PRIVATE cellsim::controller)
    cellsim_set_project_warnings(
      cellsim_phase3_controller_smoke
      ${CELLSIM_WARNINGS_AS_ERRORS}
    )
    cellsim_enable_sanitizers(cellsim_phase3_controller_smoke)
    add_test(NAME phase3.controller_smoke COMMAND cellsim_phase3_controller_smoke)
    set_tests_properties(phase3.controller_smoke PROPERTIES LABELS "smoke;integration")

    add_executable(cellsim_phase5_handover_smoke tests/smoke/phase5_handover_smoke.cpp)
    target_link_libraries(
      cellsim_phase5_handover_smoke
      PRIVATE
        cellsim::client
        cellsim::tower
    )
    cellsim_set_project_warnings(
      cellsim_phase5_handover_smoke
      ${CELLSIM_WARNINGS_AS_ERRORS}
    )
    cellsim_enable_sanitizers(cellsim_phase5_handover_smoke)
    add_test(NAME phase5.handover_smoke COMMAND cellsim_phase5_handover_smoke)
    set_tests_properties(phase5.handover_smoke PROPERTIES LABELS "smoke;integration")

    add_executable(cellsim_phase6_runner_smoke tests/smoke/phase6_runner_smoke.cpp)
    target_link_libraries(cellsim_phase6_runner_smoke PRIVATE cellsim::runner)
    cellsim_set_project_warnings(
      cellsim_phase6_runner_smoke
      ${CELLSIM_WARNINGS_AS_ERRORS}
    )
    cellsim_enable_sanitizers(cellsim_phase6_runner_smoke)
    add_test(
      NAME phase6.runner_smoke
      COMMAND cellsim_phase6_runner_smoke "${CMAKE_CURRENT_SOURCE_DIR}"
    )
    set_tests_properties(phase6.runner_smoke PROPERTIES LABELS "smoke;e2e")

    add_test(
      NAME phase8.sigint_smoke
      COMMAND
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/sigint_smoke.sh"
        "$<TARGET_FILE:cell-sim>"
        "${CMAKE_CURRENT_SOURCE_DIR}"
    )

    add_test(
      NAME classic.process_smoke
      COMMAND
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/classic_process_smoke.sh"
        "$<TARGET_FILE:simulator>"
        "$<TARGET_FILE:generator>"
        "$<TARGET_FILE:stop>"
    )
    set_tests_properties(
      classic.process_smoke
      PROPERTIES
        LABELS "classic;integration;e2e"
        RESOURCE_LOCK classic_loopback_ports
        TIMEOUT 15
    )
    set_tests_properties(
      phase8.sigint_smoke
      PROPERTIES
        LABELS "integration;e2e"
        TIMEOUT 30
    )

    if(CELLSIM_ENABLE_GUI AND CELLSIM_ENABLE_GUI_SMOKE_TEST)
      add_executable(cellsim_phase7_gui_smoke tests/smoke/phase7_gui_smoke.cpp)
      target_link_libraries(
        cellsim_phase7_gui_smoke
        PRIVATE
          cellsim::runner
          cellsim::visualization_sfml
      )
      cellsim_set_project_warnings(
        cellsim_phase7_gui_smoke
        ${CELLSIM_WARNINGS_AS_ERRORS}
      )
      cellsim_enable_sanitizers(cellsim_phase7_gui_smoke)
      add_test(
        NAME phase7.gui_smoke
        COMMAND cellsim_phase7_gui_smoke "${CMAKE_CURRENT_SOURCE_DIR}"
      )
      set_tests_properties(
        phase7.gui_smoke
        PROPERTIES
          LABELS "gui"
          TIMEOUT 45
      )
    endif()
  endif()

  if(CELLSIM_ENABLE_GTEST)
    cellsim_configure_test_dependencies()

    add_executable(
      cellsim_unit_tests
      tests/unit/cli_test.cpp
      tests/unit/controller_state_test.cpp
      tests/unit/model_test.cpp
      tests/unit/net_frame_test.cpp
    )
    if(CELLSIM_ENABLE_JSON)
      target_sources(
        cellsim_unit_tests
        PRIVATE
          tests/integration/controller_server_test.cpp
          tests/unit/classic_test.cpp
          tests/unit/message_config_test.cpp
      )
    endif()
    target_link_libraries(
      cellsim_unit_tests
      PRIVATE
        cellsim::model
        cellsim::protocol
        cellsim::controller
        $<$<BOOL:${CELLSIM_ENABLE_JSON}>:cellsim::application>
        $<$<BOOL:${CELLSIM_ENABLE_JSON}>:cellsim::classic>
        GTest::gtest_main
    )
    target_compile_definitions(
      cellsim_unit_tests
      PRIVATE CELLSIM_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    )
    cellsim_set_project_warnings(cellsim_unit_tests ${CELLSIM_WARNINGS_AS_ERRORS})
    cellsim_enable_sanitizers(cellsim_unit_tests)

    include(GoogleTest)
    gtest_discover_tests(
      cellsim_unit_tests
      TEST_PREFIX "unit."
      PROPERTIES LABELS "unit;integration"
    )
  endif()
endif()

include(GNUInstallDirs)
install(TARGETS cell-sim RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(CELLSIM_ENABLE_JSON)
  install(TARGETS simulator vehicle generator stop RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()
install(DIRECTORY configs/ DESTINATION ${CMAKE_INSTALL_DATADIR}/cell-sim/configs)
