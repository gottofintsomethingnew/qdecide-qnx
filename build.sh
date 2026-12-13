#!/bin/sh
# build.sh — compile the QDecide prototypes with the QNX 8.0 toolchain.
# QNX_HOST points at the SDP host tools, QNX_TARGET at the target root.
set -e
QCC="${QCC:-qcc}"
command -v "$QCC" >/dev/null 2>&1 || QCC=qcc.exe
command -v "$QCC" >/dev/null 2>&1 || { echo "error: qcc not found on PATH (QNX 8.0 SDP needed)" >&2; exit 1; }

mkdir -p o
CFLAGS="-V gcc_ntox86_64 -O2 -Wall -D_POSIX_C_SOURCE=200809L"
"$QCC" $CFLAGS -o o/sensors     src/qnx/sensors.c -lsocket -lm
"$QCC" $CFLAGS -o o/evaluator_p src/qnx/evaluator.c -DQD_ROLE=0 -lm
"$QCC" $CFLAGS -o o/evaluator_h src/qnx/evaluator.c -DQD_ROLE=1 -lm
"$QCC" $CFLAGS -o o/evaluator_c src/qnx/evaluator.c -DQD_ROLE=2 -lm
"$QCC" $CFLAGS -o o/fusion      src/qnx/fusion.c -lsocket -lm
echo "binaries in o/"
