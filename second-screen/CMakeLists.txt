cmake_minimum_required(VERSION 3.16)
project(doorknob_second_screen C)
set(CMAKE_C_STANDARD 99)

file(GLOB SECOND_SCREEN_SOURCES CONFIGURE_DEPENDS second_screen/*.c)
add_library(second_screen STATIC ${SECOND_SCREEN_SOURCES})
target_include_directories(second_screen PUBLIC second_screen)

include(CTest)
if(BUILD_TESTING)
    # Needs no ROM: the tests make their own memory, font and window.
    function(second_screen_program name source)
        add_executable(${name} ${source})
        target_link_libraries(${name} PRIVATE second_screen)
        if(NOT MSVC)
            target_compile_options(${name} PRIVATE -UNDEBUG)
        endif()
    endfunction()
    second_screen_program(minimal examples/minimal.c)
    add_test(NAME minimal COMMAND minimal)
    second_screen_program(second_screen_test tests/second_screen_test.c)
    add_test(NAME second_screen_test COMMAND second_screen_test)
    second_screen_program(second_screen_rhythm_test tests/second_screen_rhythm_test.c)
    add_test(NAME second_screen_rhythm_test COMMAND second_screen_rhythm_test)
    second_screen_program(combo_check tools/combo_check.c)

    # A recording of the stand-in game must pass, and one of a game that breaks the rules must not.
    foreach(wrong 0 1 2)
        add_test(NAME combo_record_${wrong} COMMAND second_screen_rhythm_test --record combo-${wrong}.txt ${wrong})
        add_test(NAME combo_check_${wrong} COMMAND combo_check combo-${wrong}.txt)
        set_tests_properties(combo_record_${wrong} PROPERTIES FIXTURES_SETUP combo_${wrong})
        set_tests_properties(combo_check_${wrong} PROPERTIES FIXTURES_REQUIRED combo_${wrong})
        if(wrong)
            set_tests_properties(combo_check_${wrong} PROPERTIES WILL_FAIL TRUE)
        endif()
    endforeach()

    # Random play and broken game memory, with the compiler's checks for bad accesses.
    if(NOT MSVC AND NOT MINGW)
        add_executable(second_screen_stress_test tests/second_screen_stress_test.c ${SECOND_SCREEN_SOURCES})
        target_include_directories(second_screen_stress_test PRIVATE second_screen)
        target_compile_options(second_screen_stress_test PRIVATE -UNDEBUG
            -fsanitize=address,undefined -fno-sanitize-recover=all)
        set_target_properties(second_screen_stress_test PROPERTIES C_STANDARD 11)  # its clock
        target_link_options(second_screen_stress_test PRIVATE -fsanitize=address,undefined)
        add_test(NAME second_screen_stress_test COMMAND second_screen_stress_test)
    endif()
endif()
