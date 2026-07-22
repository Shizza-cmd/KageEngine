# Общие флаги компиляции Kage: предупреждения как ошибки, C11 для ядра.

function(kage_set_c_warnings target)
  target_compile_options(${target} PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
    -Wshadow
    -Wconversion
    -Wstrict-prototypes
  )
endfunction()

function(kage_set_cxx_warnings target)
  target_compile_options(${target} PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
    -Wshadow
    -Wconversion
    -fno-exceptions
    -fno-rtti
  )
endfunction()
