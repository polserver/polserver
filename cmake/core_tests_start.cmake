# The interpreter configure found and checked for aiosmtpd. A find_package in script mode can
# find a different one, which then lacks the module.
set(Python3_EXECUTABLE "${python}")
# runshard.py starts the Python helpers and POL, and stops the helpers once POL exits. Its own
# timeout sits below this one, so it can stop what it started before cmake kills it.
set(runshard_args ${testdir} ${pol} --timeout 870)
if(testemail)
  list(APPEND runshard_args --email)
endif()
execute_process(
  COMMAND ${Python3_EXECUTABLE} ${testdir}/runshard.py ${runshard_args}
  COMMAND_ECHO STDOUT
  WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
  RESULT_VARIABLE res
  TIMEOUT 900
)
if(NOT "${res}" STREQUAL "0")
  message(SEND_ERROR "${res}")
endif()
