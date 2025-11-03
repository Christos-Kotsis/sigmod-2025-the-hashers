#!/usr/bin/env bash

# path to plans file
PLANS_FILE="plans.json"

# executables
BS_EXEC="./build/fast_BS"
RH_EXEC="./build/fast_RH"
CK_EXEC="./build/fast_CK"
HS_EXEC="./build/fast_HS"

run_BS() {
    echo ">>> Building fast_BS"
    cmake --build build --target fast_BS -j$(nproc) || exit 1
    echo ">>> Running fast_BS"
    "$BS_EXEC" "$PLANS_FILE"
}

run_RH() {
    echo ">>> Building fast_RH"
    cmake --build build --target fast_RH -j$(nproc) || exit 1
    echo ">>> Running fast_RH"
    "$RH_EXEC" "$PLANS_FILE"
}

run_CK() {
    echo ">>> Building fast_CK"
    cmake --build build --target fast_CK -j$(nproc) || exit 1
    echo ">>> Running fast_CK"
    "$CK_EXEC" "$PLANS_FILE"
}

run_HS() {
    echo ">>> Building fast_HS"
    cmake --build build --target fast_HS -j$(nproc) || exit 1
    echo ">>> Running fast_HS"
    "$HS_EXEC" "$PLANS_FILE"
}

run_ALL() {
    run_BS
    run_RH
    run_CK
    run_HS
}

usage() {
    echo "Usage: $0 [BS | RH | CK | HS | ALL]"
    exit 1
}

if [ "$#" -ne 1 ]; then
    echo "Error: you must provide exactly one argument."
    usage
fi

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -Wno-dev
arg="$1"
case "$arg" in
    BS)
        run_BS
        ;;
    RH)
        run_RH
        ;;
    CK)
        run_CK
        ;;
    HS)
        run_HS
        ;;
    ALL)
        run_ALL
        ;;
    *)
        usage
        ;;
esac

exit $?
