# Builds the synthetic demo directories, runs build-footprint-diff and compares the reports with
# the committed ones in examples/desktop-app byte for byte. With -DUPDATE=ON, rewrites them.
cmake_minimum_required(VERSION 3.20)

set(example "${SOURCE_DIR}/examples/desktop-app")
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

foreach(side old new)
  execute_process(COMMAND "${MAKE_TREE}" "${example}/${side}.layout" "${WORK_DIR}/${side}" RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "make_tree ${side} failed: ${rc}")
  endif()
endforeach()

# Keep in sync with the commands shown in examples/desktop-app/README.md.
set(labels --old-label v1.4.0 --new-label v1.5.0)
set(threshold_args ${labels}
  --max-total-increase 10%
  --max-file-increase 1MiB
  --max-extension-increase 25%)
set(budget_args ${labels} --budget "${example}/budget.ini")

# check_reports(<report file prefix> <args>...): text and JSON reports, both with exit code 1.
function(check_reports prefix)
  foreach(format text json)
    if(format STREQUAL "text")
      set(file ${prefix}.txt)
    else()
      set(file ${prefix}.json)
    endif()
    # OUTPUT_FILE keeps the exact bytes (CMake would rewrite line endings in a variable on Windows).
    set(actual "${WORK_DIR}/${file}")
    execute_process(
      COMMAND "${CLI}" ${ARGN} --format ${format} old new
      WORKING_DIRECTORY "${WORK_DIR}"
      OUTPUT_FILE "${actual}"
      RESULT_VARIABLE rc)
    if(NOT rc EQUAL 1)
      message(FATAL_ERROR "${file}: expected exit code 1 (thresholds exceeded), got ${rc}")
    endif()
    if(UPDATE)
      execute_process(COMMAND "${CMAKE_COMMAND}" -E copy "${actual}" "${example}/${file}" RESULT_VARIABLE rc)
      if(NOT rc EQUAL 0)
        message(FATAL_ERROR "could not update examples/desktop-app/${file}")
      endif()
      message(STATUS "updated examples/desktop-app/${file}")
    else()
      execute_process(COMMAND "${CMAKE_COMMAND}" -E compare_files "${actual}" "${example}/${file}" RESULT_VARIABLE rc)
      if(NOT rc EQUAL 0)
        message(FATAL_ERROR "examples/desktop-app/${file} is out of date or differs; actual output is in ${actual}")
      endif()
      message(STATUS "examples/desktop-app/${file} matches byte for byte")
    endif()
  endforeach()
endfunction()

check_reports(report ${threshold_args})
check_reports(budget-report ${budget_args})
