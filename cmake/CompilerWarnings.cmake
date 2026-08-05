function(cellsim_set_project_warnings target warnings_as_errors)
  if(MSVC)
    set(project_warnings /W4 /permissive-)
  else()
    set(project_warnings
      -Wall
      -Wextra
      -Wpedantic
      -Wconversion
      -Wsign-conversion
      -Wshadow
      -Wformat=2
      -Wnull-dereference
      -Wdouble-promotion
    )
  endif()

  if(warnings_as_errors)
    if(MSVC)
      list(APPEND project_warnings /WX)
    else()
      list(APPEND project_warnings -Werror)
    endif()
  endif()

  target_compile_options(${target} PRIVATE ${project_warnings})
endfunction()
