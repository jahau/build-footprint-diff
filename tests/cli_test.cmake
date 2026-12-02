# End-to-end tests of the command-line interface: exit codes, usage errors, threshold
# boundaries, Unicode arguments and paths. Run by CTest (see CMakeLists.txt).
cmake_minimum_required(VERSION 3.20)

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

set(failures 0)

function(make_tree name)
  set(layout "${WORK_DIR}/${name}.layout")
  string(REPLACE ";" "\n" content "${ARGN}")
  file(WRITE "${layout}" "${content}\n")
  execute_process(COMMAND "${MAKE_TREE}" "${layout}" "${WORK_DIR}/${name}" RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "make_tree ${name} failed: ${rc}")
  endif()
endfunction()

# run_case(<name> <expected exit code> <regex that stdout+stderr must match> <args>...)
function(run_case name expected_rc regex)
  execute_process(
    COMMAND "${CLI}" ${ARGN}
    WORKING_DIRECTORY "${WORK_DIR}"
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err
    RESULT_VARIABLE rc
    ENCODING UTF8)
  set(all "${out}${err}")
  if(NOT rc STREQUAL expected_rc)
    message(SEND_ERROR "[${name}] exit code ${rc}, expected ${expected_rc}\n${all}")
  elseif(NOT all MATCHES "${regex}")
    message(SEND_ERROR "[${name}] output does not match '${regex}':\n${all}")
  else()
    message(STATUS "[${name}] ok")
  endif()
endfunction()

make_tree(a "1000\tx.bin" "500\tlib/y.so" "0\tempty.txt")
make_tree(b "1050\tx.bin" "500\tlib/y.so" "0\tempty.txt")
make_tree(same "1000\tx.bin" "500\tlib/y.so" "0\tempty.txt")
make_tree(grow "1000\tx.bin" "500\tlib/y.so" "0\tempty.txt" "200\tlib/new.so")
make_tree(empty1)
make_tree(empty2)
make_tree(unicode-vanha "10\tresurssit/ääni.pak" "20\t日本語/ファイル.bin")
make_tree(unicode-uusi "15\tresurssit/ääni.pak" "20\t日本語/ファイル.bin" "5\tresurssit/naïve file.txt")
make_tree(nested "1\touter.bin" "1\tinner/inner.bin")

run_case(version 0 "^0\\.1\\.0\n$" --version)
run_case(help 0 "Usage:" --help)
run_case(no-args 2 "expected two directories")
run_case(one-arg 2 "expected two directories" a)
run_case(three-args 2 "expected two directories" a b same)
run_case(missing-old 2 "old directory is not a directory" does-not-exist b)
run_case(missing-new 2 "new directory is not a directory" a does-not-exist)
run_case(file-not-dir 2 "old directory is not a directory" a.layout b)
run_case(same-dir 2 "must be separate" a a)
run_case(nested-dir 2 "must be separate" nested nested/inner)
run_case(bad-format 2 "--format must be text or json" --format xml a b)
run_case(bad-amount 2 "--max-total-increase: " --max-total-increase 5%% a b)
run_case(bad-unit 2 "unknown unit" --max-file-increase 5PB a b)
run_case(too-many-decimals 2 "at most two decimals" --max-total-increase 1.234% a b)
run_case(bad-depth 2 "at most 32" --depth 33 a b)
run_case(unknown-option 2 "unknown option --frobnicate" --frobnicate a b)
run_case(missing-value 2 "--top needs a value" a b --top)
run_case(same-labels 2 "must differ" --old-label x --new-label x a b)

run_case(identical 0 "Total change: 0 B \\(0\\.00%, 0 bytes\\)" same a)
run_case(empty-trees 0 "old: 0 files, 0 B" empty1 empty2)
run_case(empty-to-full 0 "Entries: 3 added, 0 removed" empty1 a)
run_case(full-to-empty 0 "Total change: -1\\.5 KiB \\(-100\\.00%" a empty1)
run_case(growth 0 "Total change: \\+50 B \\(\\+3\\.33%, 50 bytes\\)" a b)

# Threshold boundaries: total grows from 1500 to 1550 bytes (+3.33...%), x.bin by 50 bytes (+5%).
run_case(total-pct-equal-ok 0 "total increase <= 3\\.34%: ok" --max-total-increase 3.34% a b)
run_case(total-pct-over 1 "total increase <= 3\\.33%: EXCEEDED" --max-total-increase 3.33% a b)
run_case(file-pct-equal-ok 0 "file increase <= 5%: ok" --max-file-increase 5% a b)
run_case(file-pct-over 1 "x\\.bin: \\+50 B \\(\\+5\\.00%\\)" --max-file-increase 4.99% a b)
run_case(file-bytes-equal-ok 0 "file increase <= 50: ok" --max-file-increase 50 a b)
run_case(file-bytes-over 1 "file increase <= 49: EXCEEDED" --max-file-increase 49 a b)
run_case(decrease-never-exceeds 0 "total increase <= 0%: ok" --max-total-increase 0% b a)
run_case(new-file-pct-ignored 0 "file increase <= 1%: ok" --max-file-increase 1% a grow)
run_case(new-file-bytes-applies 1 "lib/new\\.so: \\+200 B \\(no previous size\\)" --max-file-increase 100 a grow)
run_case(extension-threshold 1 "extension increase <= 10%: EXCEEDED \\(1\\)\n    \\.so:" --max-extension-increase 10% a grow)
run_case(directory-threshold 1 "directory increase <= 199: EXCEEDED \\(1\\)\n    lib:" --max-directory-increase 199 a grow)
run_case(directory-depth-0 0 "By directory \\(depth 0\\):\n.*\n  \\." --depth 0 a grow)
run_case(repeated-thresholds 1 "ok\n.*EXCEEDED" --max-total-increase 50% --max-total-increase 1% a b)
run_case(json 0 "\"schemaVersion\": \"1\\.0\".*\"thresholdExceeded\": false" --format json a b)
run_case(json-threshold 1 "\"exceeded\": true" --format=json --max-file-increase=1 a b)
run_case(labels 0 "release-1: 3 files.*release-2: 3 files" --old-label release-1 --new-label release-2 a b)

# Unicode directory names in arguments and Unicode file names in the trees.
run_case(unicode 0 "resurssit/ääni\\.pak" unicode-vanha unicode-uusi)
run_case(unicode-added 0 "resurssit/naïve file\\.txt" unicode-vanha unicode-uusi)
run_case(unicode-json 0 "\"path\": \"resurssit/ääni\\.pak\"" --format json unicode-vanha unicode-uusi)
run_case(unicode-cjk-group 0 "\"directory\": \"日本語\"" --format json unicode-vanha unicode-uusi)

# Absolute paths of the inputs never appear in reports.
execute_process(COMMAND "${CLI}" --format json "${WORK_DIR}/a" "${WORK_DIR}/b" OUTPUT_VARIABLE out ENCODING UTF8)
string(FIND "${out}" "${WORK_DIR}" pos)
if(NOT pos EQUAL -1)
  message(SEND_ERROR "[no-absolute-paths] report contains the input path")
endif()
