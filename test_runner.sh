#!/usr/bin/env bash
set -u

compiler="./bin/shionn"
test_dir="test"
out_dir="bin/test"

mkdir -p "$out_dir"

if ! find "$test_dir" -maxdepth 1 -name '*.shn' -print -quit | grep -q .; then
    echo "no .shn tests found in $test_dir/"
    exit 0
fi

passed=0
failed=0

while IFS= read -r file; do
    name="$(basename "$file" .shn)"
    exe="$out_dir/$name"
    compile_log="$out_dir/$name.compile.log"
    run_log="$out_dir/$name.run.log"

    if "$compiler" "$file" -o "$exe" >"$compile_log" 2>&1 && "$exe" >"$run_log" 2>&1; then
        echo "PASS $file"
        passed=$((passed + 1))
    else
        echo "FAIL $file"
        echo "---- compile log ----"
        cat "$compile_log"
        echo "---- run log ----"
        if [ -f "$run_log" ]; then
            cat "$run_log"
        else
            echo "(program did not run)"
        fi
        failed=$((failed + 1))
    fi
done < <(find "$test_dir" -maxdepth 1 -name '*.shn' | sort)

echo
echo "passed: $passed"
echo "failed: $failed"

if [ "$failed" -ne 0 ]; then
    exit 1
fi
