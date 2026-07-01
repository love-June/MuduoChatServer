#!/bin/bash
BIN=/home/xd/code/MuduoChatServer/bin
LOG=/tmp/server.log

run_one() {
    local label="$1"
    local extra="$2"
    local conc="$3"
    local total="$4"
    local scenario="$5"

    echo ""
    echo "=========================================="
    echo "  $label"
    echo "  concurrency=$conc total=$total scenario=$scenario"
    echo "=========================================="

    fuser -k 6000/tcp 2>/dev/null
    sleep 1
    $BIN/ChatServer 127.0.0.1 6000 $extra > $LOG 2>&1 &
    sleep 2
    $BIN/ChatBench --ip 127.0.0.1 --port 6000 --scenario "$scenario" --concurrency $conc --total $total 2>/dev/null
    fuser -k 6000/tcp 2>/dev/null
    sleep 1
}

echo "Rebuilding..."
cd /home/xd/code/MuduoChatServer/build && make -j8 > /dev/null 2>&1
echo "Build done."

# ==================== 维度2: 业务QPS压测 ====================

echo ""
echo "╔══════════════════════════════════════════════════╗"
echo "║  DIMENSION 2: Business QPS / API Bench         ║"
echo "╚══════════════════════════════════════════════════╝"

# 2.1 登录 - 不同并发梯度
for c in 10 50 100 200; do
    run_one "LOGIN conc=$c" "" $c 1000 login
done

# 2.2 注册 - 100并发
run_one "REGISTER conc=100" "" 100 500 register

echo ""
echo "╔══════════════════════════════════════════════════╗"
echo "║  DIMENSION 3: Middleware Bottleneck            ║"
echo "╚══════════════════════════════════════════════════╝"

# 3.1 无线程池模式（DB直压）
run_one "NO-POOL Login conc=100" "--no-pool" 100 500 login

echo ""
echo "=== ALL DIMENSION TESTS DONE ==="
