# No SDK or mod in this isolated directory. Even an early refusal must leave
# a usable report next to the executable and finish unattended.
string(RANDOM LENGTH 12 id)
set(dir "${CMAKE_CURRENT_BINARY_DIR}/fg diagnostic ${id}")
file(MAKE_DIRECTORY "${dir}")
file(COPY_FILE "${PROBE}" "${dir}/native-fg-tests.exe")
file(WRITE "${dir}/dlssg_sm86.ini" "[FrameGeneration]\nEngine=DLSS\nMaxGeneratedFrames=1\n")
execute_process(COMMAND "${dir}/native-fg-tests.exe" --report-only RESULT_VARIABLE result TIMEOUT 20)
if(NOT result STREQUAL "3")
  message(FATAL_ERROR "Expected an unavailable runtime, got ${result}")
endif()
file(READ "${dir}/diagnostic-dlssg.txt" report)
foreach(field "sm86_config=1 extra_limit=1" "sm86_loader=0" "sm86_backend=0" "sm86_log=missing"
              "RESULT=UNAVAILABLE" "sl.interposer.dll")
  string(FIND "${report}" "${field}" pos)
  if(pos EQUAL -1)
    message(FATAL_ERROR "Missing ${field} in ${report}")
  endif()
endforeach()
# The combined suite must not report a stale success or overwrite the user's R2 report.
file(COPY_FILE "${LIVE}" "${dir}/native-fg-live.exe")
file(COPY_FILE "${ADAPTER}" "${dir}/lens-nvngx.dll")
file(WRITE "${dir}/diagnostic-mire-6x.txt" "best_confirmed=6\nRESULT=EXTRA_PRESENTS\n")
execute_process(COMMAND "${dir}/native-fg-live.exe" --report-only RESULT_VARIABLE result TIMEOUT 30)
file(READ "${dir}/diagnostic-6x.txt" suite)
file(READ "${dir}/diagnostic-dlssg.txt" previous)
if(NOT result STREQUAL "1" OR NOT previous STREQUAL report OR
   NOT suite MATCHES "pattern_exit=3" OR NOT suite MATCHES "reason=missing_model" OR
   NOT suite MATCHES "SUITE_RESULT=INCOMPLETE" OR suite MATCHES "best_confirmed=6|live_6x_both=1")
  message(FATAL_ERROR "Unexpected combined result ${result} in ${suite}")
endif()
file(REMOVE "${dir}/native-fg-tests.exe" "${dir}/dlssg_sm86.ini" "${dir}/diagnostic-dlssg.txt"
            "${dir}/native-fg-live.exe" "${dir}/lens-nvngx.dll"
            "${dir}/diagnostic-6x.txt" "${dir}/diagnostic-mire-6x.txt")
