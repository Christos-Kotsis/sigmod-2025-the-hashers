#!/usr/bin/env bash

# executables
RH_EXEC="./build/unit_tests_RH"
CK_EXEC="./build/unit_tests_CK"
HS_EXEC="./build/unit_tests_HS"
UC_EXEC="./build/unit_tests_UC"
CB_EXEC="./build/unit_tests_ColumnBuilder"
MC_EXEC="./build/unit_tests_MyColumnar"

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

run_UC() {
    echo ">>> Building unit_tests_UC"
    cmake --build build -- -j $(nproc) unit_tests_UC || exit 1
    echo ">>> Running unit_tests_UC"
    "$UC_EXEC"
}

run_CB() {
    echo ">>> Building unit_tests_ColumnBuilder"
    cmake --build build -- -j $(nproc) unit_tests_ColumnBuilder || exit 1
    echo ">>> Running unit_tests_ColumnBuilder"
    "$CB_EXEC"
}

run_MC() {
    echo ">>> Building unit_tests_MyColumnar"
    cmake --build build -- -j $(nproc) unit_tests_MyColumnar || exit 1
    echo ">>> Running unit_tests_MyColumnar"
    "$MC_EXEC"
}

run_ALL() {
    run_RH
    run_CK
    run_HS
    run_UC
    run_CB
    run_MC
}

usage() {
    echo "Usage: $0 [RH | CK | HS | UC | MC | CB | ALL]"
    exit 1
}

if [ "$#" -ne 1 ]; then
    echo "Error: you must provide exactly one argument."
    usage
fi

cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -Wno-dev
arg="$1"
case "$arg" in
    RH)
        run_RH
        ;;
    CK)
        run_CK
        ;;
    HS)
        run_HS
        ;;
    UC)
        run_UC
        ;;
    CB)
        run_CB
        ;;
    MC)
        run_MC
        ;;
    ALL)
        run_ALL
        ;;
    *)
        usage
        ;;
esac

exit $?