#!/usr/bin/env bash

# executables
RH_EXEC="./build/unit_tests_RH"
CK_EXEC="./build/unit_tests_CK"
HS_EXEC="./build/unit_tests_HS"

run_RH() {
    echo ">>> Building unit_tests_RH"
    cmake --build build -- -j $(nproc) unit_tests_RH || exit 1
    echo ">>> Running unit_tests_RH"
    "$RH_EXEC"
}

run_CK() {
    echo ">>> Building unit_tests_CK"
    cmake --build build -- -j $(nproc) unit_tests_CK || exit 1
    echo ">>> Running unit_tests_CK"
    "$CK_EXEC"
}

run_HS() {
    echo ">>> Building unit_tests_HS"
    cmake --build build -- -j $(nproc) unit_tests_HS || exit 1
    echo ">>> Running unit_tests_HS"
    "$HS_EXEC"
}

run_ALL() {
    run_RH
    run_CK
    run_HS
}

usage() {
    echo "Usage: $0 [RH | CK | HS | ALL]"
    exit 1
}

if [ "$#" -ne 1 ]; then
    echo "Error: you must provide exactly one argument."
    usage
fi

arg="$1"
case "$arg" in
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
    ALL)
        cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -Wno-dev
        run_ALL
        ;;
    *)
        usage
        ;;
esac

exit $?