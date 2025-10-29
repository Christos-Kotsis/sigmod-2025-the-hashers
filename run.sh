#!/usr/bin/env bash

# path to plans file
PLANS_FILE="plans.json"

# executables
BASE_EXEC="./build/fast_base"
RH_EXEC="./build/fast_RH"
CK_EXEC="./build/fast_CK"
HS_EXEC="./build/fast_HS"

run_base() {
    echo ">>> Building fast_base"
    cmake --build build --target fast_base -j$(nproc)
    echo ">>> Running fast_base"
    "$BASE_EXEC" "$PLANS_FILE"
}

run_RH() {
    echo ">>> Building fast_RH"
    cmake --build build --target fast_RH -j$(nproc)
    echo ">>> Running fast_RH"
    "$RH_EXEC" "$PLANS_FILE"
}

run_CK() {
    echo ">>> Building fast_CK"
    cmake --build build --target fast_CK -j$(nproc)
    echo ">>> Running fast_CK"
    "$CK_EXEC" "$PLANS_FILE"
}

run_HS() {
    echo ">>> Building fast_HS"
    cmake --build build --target fast_HS -j$(nproc)
    echo ">>> Running fast_HS"
    "$HS_EXEC" "$PLANS_FILE"
}

run_all() {
    run_base
    run_RH
    run_CK
    run_HS
}

usage() {
    echo "Usage: $0 [base | RH | CK | HS | all]"
    exit 1
}

if [ "$#" -ne 1 ]; then
    echo "Error: you must provide exactly one argument."
    usage
fi


arg="$1"
case "$arg" in
    base)
        cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -Wno-dev
        run_base
        ;;
    RH)
        cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -Wno-dev
        run_RH
        ;;
    CK)
        cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -Wno-dev
        run_CK
        ;;
    HS)
        cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -Wno-dev
        run_HS
        ;;
    all)
        cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -Wno-dev
        run_all
        ;;
    *)
        usage
        ;;
esac
