#!/usr/bin/env bash

# path to plans file
PLANS_FILE="plans.json"

# executables
EXEC="./build/fast"

if [ "$#" -ne 0 ]; then
    echo "Error: you must provide exactly one argument."
    echo "Usage: $0"
    exit 1
fi

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -Wno-dev

echo ">>> Building fast"
cmake --build build --target fast -j$(nproc) || exit 1

echo ">>> Running fast"
"$EXEC" "$PLANS_FILE"

exit $?
