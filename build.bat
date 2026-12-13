@echo off
rem build.bat - compile the QDecide prototype binaries (Windows host, QNX 8.0).
rem Requires QNX_HOST (set by qnxsdp-env.bat) or qcc on PATH.
if not "%QNX_HOST%"=="" set PATH=%QNX_HOST%\usr\bin;%PATH%

where qcc >nul 2>nul
if errorlevel 1 (
    echo error: qcc not found. Run qnxsdp-env.bat first (QNX SDP 8.0)
    exit /b 1
)

if not exist o mkdir o

set CFLAGS=-V gcc_ntox86_64 -O2 -Wall -D_POSIX_C_SOURCE=200809L
qcc %CFLAGS% -o o\sensors     src\qnx\sensors.c -lsocket -lm     || exit /b 1
qcc %CFLAGS% -o o\evaluator_p src\qnx\evaluator.c -DQD_ROLE=0 -lm || exit /b 1
qcc %CFLAGS% -o o\evaluator_h src\qnx\evaluator.c -DQD_ROLE=1 -lm || exit /b 1
qcc %CFLAGS% -o o\evaluator_c src\qnx\evaluator.c -DQD_ROLE=2 -lm || exit /b 1
qcc %CFLAGS% -o o\fusion      src\qnx\fusion.c -lsocket -lm      || exit /b 1

echo binaries in o\
