#!/bin/bash
BIN=/mnt/e/D_AI/Claude_Code/MuduoChatServer/bin

echo "===== 有线程池 ====="
$BIN/ChatServer 127.0.0.1 6001 &
PID=$!
sleep 3
$BIN/ChatBench --port 6001 --scenario login --concurrency 100 --total 500 2>&1 | tail -8
kill $PID 2>/dev/null
wait $PID 2>/dev/null
sleep 1

echo ""
echo "===== 无线程池 (--no-pool) ====="
$BIN/ChatServer 127.0.0.1 6002 --no-pool &
PID=$!
sleep 3
$BIN/ChatBench --port 6002 --scenario login --concurrency 100 --total 500 2>&1 | tail -8
kill $PID 2>/dev/null
wait $PID 2>/dev/null
