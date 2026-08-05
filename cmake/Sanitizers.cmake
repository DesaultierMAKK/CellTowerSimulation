function(cellsim_enable_sanitizers target)
  if(CELLSIM_ENABLE_COVERAGE AND
     (CELLSIM_ENABLE_ASAN OR CELLSIM_ENABLE_UBSAN OR CELLSIM_ENABLE_TSAN))
    message(FATAL_ERROR "Coverage and sanitizers must run in separate builds")
  endif()
  if(CELLSIM_ENABLE_TSAN AND (CELLSIM_ENABLE_ASAN OR CELLSIM_ENABLE_UBSAN))
    message(FATAL_ERROR "ThreadSanitizer must run separately from ASan and UBSan")
  endif()

  set(sanitizers "")
  if(CELLSIM_ENABLE_ASAN)
    list(APPEND sanitizers "address")
  endif()
  if(CELLSIM_ENABLE_UBSAN)
    list(APPEND sanitizers "undefined")
  endif()
  if(CELLSIM_ENABLE_TSAN)
    list(APPEND sanitizers "thread")
  endif()

  if(sanitizers)
    list(JOIN sanitizers "," enabled_sanitizers)
    target_compile_options(
      ${target}
      PRIVATE
        -fsanitize=${enabled_sanitizers}
        -fno-omit-frame-pointer
    )
    target_link_options(${target} PRIVATE -fsanitize=${enabled_sanitizers})
  endif()

  if(CELLSIM_ENABLE_COVERAGE)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
      message(FATAL_ERROR "Coverage requires GCC or Clang")
    endif()
    target_compile_options(${target} PRIVATE --coverage -O0 -g)
    target_link_options(${target} PRIVATE --coverage)
  endif()
endfunction()
