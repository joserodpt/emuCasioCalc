# Runs a test add-in headless in DIR, starting with empty storage, and checks
# the file it leaves in storage/fls0 (CMakeLists.txt's storage_test):
#   cmake -DEMULATOR=... -DDIR=... -DADDIN=... -DMARKER=file -DEXPECT=regex
#         [-DRUNNER=wine] [-DOPTIONS=--keys;EXE] -P run_storage_test.cmake
file(MAKE_DIRECTORY "${DIR}")
file(REMOVE_RECURSE "${DIR}/storage")
execute_process(COMMAND ${RUNNER} "${EMULATOR}" --headless ${OPTIONS} "${ADDIN}"
  WORKING_DIRECTORY "${DIR}" RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "the emulator exited with ${result}")
endif()
set(marker "${DIR}/storage/fls0/${MARKER}")
if(NOT EXISTS "${marker}")
  message(FATAL_ERROR "the add-in left no ${MARKER}")
endif()
file(READ "${marker}" text)
message(STATUS "${MARKER}: ${text}")
if(NOT text MATCHES "${EXPECT}")
  message(FATAL_ERROR "${MARKER} doesn't match ${EXPECT}")
endif()
