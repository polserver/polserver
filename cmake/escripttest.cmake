#EScript test suite
#
# Files of a test, next to each other. Every .src needs an .out or an .err.
#   .src            the script
#   .out            expected output of the script, can be empty
#   .optimized.out  replaces .out in the shortcircuit pass
#   .err            part of the expected compiler error, for a script that must not compile
#   .exr            part of the expected runtime error, for a script that must fail while it
#                   runs. Needs an .out with the output before the failure.
#
# Written by a test run and removed again:
#   .ecl .lst .dbg .ast  output of ecompile
#   .tst                 actual output of the script
#   .unformatted.src     copy of the .src while the format pass rewrites it
#   .formatted.src       script that failed in the format pass, see keepfailedformats
#
# CMakeLists.txt adds no test for a directory whose name starts with an underscore.

if(NOT DEFINED testdir)
  message(FATAL_ERROR "testdir not defined")
endif()
if(NOT DEFINED subtest)
  message(FATAL_ERROR "subtest not defined")
endif()
if(NOT DEFINED runecl)
  message(FATAL_ERROR "runecl not defined")
endif()
if(NOT DEFINED ecompile)
  message(FATAL_ERROR "ecompile not defined")
endif()
if(NOT DEFINED git)
  message(FATAL_ERROR "git not defined")
endif()

# Uncomment to not delete failed formatted files (will be saved as {scriptname}.formatted.src)
# set(keepfailedformats TRUE)

function (cleanup scriptname)
  foreach (ext .ecl .tst .lst .ast .unformatted.src .formatted.src .dbg)
    if(EXISTS "${scriptname}${ext}")
      if ("${ext}" STREQUAL ".formatted.src" AND DEFINED keepfailedformats)
        continue()
      endif()
      if("${ext}" STREQUAL ".unformatted.src")
        configure_file(${scriptname}${ext} ${scriptname}.src COPYONLY)
      endif()
      file(REMOVE "${scriptname}${ext}")
    endif()
  endforeach()
endfunction()

# Reads a file without trailing whitespace or CR, which git is told to ignore.
function (readnormalized path out)
  if (NOT EXISTS "${path}")
    # Unreadable: return something that cannot match, and let the diff name the file.
    set(${out} "<no ${path}>" PARENT_SCOPE)
    return()
  endif()
  file(READ "${path}" contents)
  string(REGEX REPLACE "[ \t\r]+\n" "\n" contents "${contents}")
  # A missing final newline is whitespace to git, so ignore it too.
  string(REGEX REPLACE "\n$" "" contents "${contents}")
  string(REGEX REPLACE "[ \t\r]+$" "" contents "${contents}")
  set(${out} "${contents}" PARENT_SCOPE)
endfunction()

function (compareresult scriptname result optimized)
  set (outname "${scriptname}.out")
  if (optimized AND EXISTS "${scriptname}.optimized.out")
    set (outname "${scriptname}.optimized.out")
  endif()

  # Compared here, not by git: a process per script per pass cost more than the
  # script. git only draws a mismatch.
  readnormalized("${outname}" expected)
  readnormalized("${scriptname}.tst" actual)
  if (expected STREQUAL actual)
    set(${result} 1 PARENT_SCOPE)
    return()
  endif()

  execute_process(
    COMMAND ${git} diff --no-index --ignore-space-at-eol ${outname} "${scriptname}.tst"
    ERROR_QUIET
    OUTPUT_STRIP_TRAILING_WHITESPACE
  )
  set(${result} 0 PARENT_SCOPE)
  message(SEND_ERROR "${scriptname}.src failed")
  cleanup(${scriptname})
endfunction()

function (checkprocfailure output errorfile result)
  # correct error msg from process?
  file(READ "${errorfile}" contents)
  string(FIND "${output}" "${contents}" err_found)
  if(${err_found} LESS 0)
    message(SEND_ERROR "Expected:\n${contents}\nGot:${output}")
    set(${result} 0 PARENT_SCOPE)
  else()
    set(${result} 1 PARENT_SCOPE)
  endif()
endfunction()

# A script without an expected result would never run, so fail instead of skipping it.
function (checkorphans)
  file(GLOB files RELATIVE ${testdir} ${testdir}/${subtest}/*)
  foreach(file ${files})
    # left behind by an interrupted run or by keepfailedformats
    if ("${file}" MATCHES "\\.(un)?formatted\\.src$")
      continue()
    endif()
    if ("${file}" MATCHES "^(.+)\\.src$")
      set (name "${CMAKE_MATCH_1}")
      if (NOT EXISTS "${testdir}/${name}.out" AND NOT EXISTS "${testdir}/${name}.err")
        message(SEND_ERROR "${file} has no .out or .err")
      endif()
    elseif ("${file}" MATCHES "^(.+)\\.(out|err|exr)$")
      string(REGEX REPLACE "\\.optimized$" "" name "${CMAKE_MATCH_1}")
      if (NOT EXISTS "${testdir}/${name}.src")
        message(SEND_ERROR "${file} has no .src")
      endif()
      if ("${file}" MATCHES "\\.exr$" AND NOT EXISTS "${testdir}/${name}.out")
        message(SEND_ERROR "${file} has no .out")
      endif()
    endif()
  endforeach()
endfunction()

# start of test
function (testwithcompiler)
  set (options FORMAT SHORTCIRCUIT)
  set (value )
  set (multivalue )
  cmake_parse_arguments(test "${options}" "${value}" "${multivalue}" ${ARGN})
  set (ecompilearg )
  set (testname "")
  if(test_SHORTCIRCUIT)
    set (ecompilearg -S)
    set (testname " [shortcircuit]")
  elseif(test_FORMAT)
    set (testname " [formatted]")
  endif()
  # Only add -Z for ast tests
  if(${subtest} MATCHES "ast")
    # Currently don't have formatting for typing nodes, so ignore that subtest
    # when testing formatting.
    if (test_FORMAT)
      return()
    endif()
    list (APPEND ecompilearg -Z)
  endif()
  
  file(GLOB scripts RELATIVE ${testdir} ${testdir}/${subtest}/*)
  foreach(script ${scripts})
    string(FIND "${script}" ".src" out)
    if(${out} LESS 0)
      continue()
    endif()
    string(REPLACE ".src" "" scriptname "${script}")

    message("${script}${testname}")
    if (test_FORMAT)
      if (EXISTS "${testdir}/${scriptname}.out")
        string(REPLACE ".src" ".unformatted.src" unformattedscript "${script}")
        configure_file(${testdir}/${script} ${testdir}/${unformattedscript} COPYONLY)
        execute_process( COMMAND ${ecompile} -Fi -q -C ecompile.cfg ${script}
          RESULT_VARIABLE ecompile_format_res
          OUTPUT_VARIABLE ecompile_format_out
          ERROR_VARIABLE ecompile_format_out)
      else()
        continue()
      endif()
    endif()

    if (EXISTS "${testdir}/${scriptname}.out" OR EXISTS "${testdir}/${scriptname}.err")
      execute_process( COMMAND ${ecompile} ${ecompilearg} -l -C ecompile.cfg ${script}
        RESULT_VARIABLE ecompile_res
        OUTPUT_VARIABLE ecompile_out
        ERROR_VARIABLE ecompile_out)
      if (EXISTS "${testdir}/${scriptname}.err")
        if("${ecompile_res}" STREQUAL "0")
          cleanup(${scriptname})
          message(SEND_ERROR "${scriptname}.src compiled, but should not")
        else()
          checkprocfailure("${ecompile_out}" "${testdir}/${scriptname}.err" success)
          if (NOT ${success})
            cleanup(${scriptname})
            message(SEND_ERROR "${scriptname}.src failed with different error")
          endif()
        endif()
      else()
        if(NOT "${ecompile_res}" STREQUAL "0")
          if(test_FORMAT AND DEFINED keepfailedformats)
            configure_file(${testdir}/${script} ${testdir}/${scriptname}.formatted.src)
          endif()
          cleanup(${scriptname})
          message(SEND_ERROR "${scriptname}.src did not compile")
          message(${ecompile_out})
        endif()
        execute_process( COMMAND ${runecl} -q "${scriptname}.ecl"
          OUTPUT_FILE "${scriptname}.tst"
          RESULT_VARIABLE runecl_res
          ERROR_VARIABLE runecl_out)
        if (EXISTS "${testdir}/${scriptname}.exr")
          if(NOT "${runecl_res}" STREQUAL "0")
            checkprocfailure("${runecl_out}" "${testdir}/${scriptname}.exr" success)
            if (NOT ${success})
              cleanup(${scriptname})
              message(SEND_ERROR "${scriptname}.ecl failed with different error")
            else()
              compareresult(${scriptname} success ${test_SHORTCIRCUIT})
            endif()
          else()
            cleanup(${scriptname})
            message(SEND_ERROR "${scriptname}.ecl should have failed")
          endif()
        elseif(NOT "${runecl_res}" STREQUAL "0")
          file(READ "${scriptname}.tst" contents)
          message("${runecl_out} ${contents}")
          cleanup(${scriptname})
          message(SEND_ERROR "${scriptname}.ecl did not run")
        else()
          compareresult(${scriptname} success ${test_SHORTCIRCUIT})
          # no message needed compare prints
        endif()
      endif()
      cleanup(${scriptname})
    endif()
  endforeach()
endfunction()

checkorphans()
testwithcompiler()
testwithcompiler(SHORTCIRCUIT)
testwithcompiler(FORMAT)
