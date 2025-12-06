#!/usr/bin/env bash

NUM_RUNS=7 

# path to plans file
PLANS_FILE="plans.json"

# executables
EXEC="./build/fast"

# compile
echo "COMPILATION"
echo "==========="
echo ""

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -Wno-dev
cmake --build build --target fast -j$(nproc) || exit 1

echo ""
echo ""

echo "EXECUTABLE: $EXEC"
echo "==========================="

TOTAL_TIME=0
MIN_TIME=0
MAX_TIME=0

for i in $(seq 1 $NUM_RUNS); do
    TIME_MS=$("$EXEC" "$PLANS_FILE" | grep "Total runtime:" | awk '{print $3}')
    echo "run $i: $TIME_MS ms"

    if (( $(echo "$TOTAL_TIME == 0" | bc -l) )); then
        MAX_TIME=$TIME_MS
        MIN_TIME=$TIME_MS
    else 
        if (( $(echo "$TIME_MS < $MIN_TIME" | bc -l) )); then
            MIN_TIME=$TIME_MS
        fi

        if (( $(echo "$TIME_MS > $MAX_TIME" | bc -l) )); then
            MAX_TIME=$TIME_MS
        fi
    fi
        
    TOTAL_TIME=$(echo "$TOTAL_TIME + $TIME_MS" | bc -l)
done

TIME_SUM_FILTERED=$(echo "$TOTAL_TIME - $MIN_TIME - $MAX_TIME" | bc -l)
COUNT_FILTERED=$(echo "$NUM_RUNS - 2" | bc -l)

AVG_RESULT=$(echo "$TIME_SUM_FILTERED / $COUNT_FILTERED" | bc -l)

echo "average time: $AVG_RESULT ms"
echo ""