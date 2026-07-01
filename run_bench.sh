#!/bin/bash
BIN=/home/xd/code/MuduoChatServer/bin

# Run a single bench round
# $1: mode label
# $2: extra server args (e.g. "--no-pool")
run_round() {
    echo ""
    echo "=========================================="
    echo "  $1"
    echo "=========================================="

    fuser -k 6000/tcp 2>/dev/null
    sleep 1

    # Start server with all output to file, bench to stdout
    $BIN/ChatServer 127.0.0.1 6000 $2 > /tmp/server.log 2>&1 &
    sleep 2

    # Run bench - this goes to our stdout
    $BIN/ChatBench --ip 127.0.0.1 --port 6000 --scenario login --concurrency 50 --total 500 2>/dev/null

    fuser -k 6000/tcp 2>/dev/null
    sleep 1
}

echo "Rebuilding..."
cd /home/xd/code/MuduoChatServer/build && make -j8 > /dev/null 2>&1
echo "Build done."

run_round "ROUND 1: WITH ThreadPool (16 threads)" ""
run_round "ROUND 2: NO ThreadPool (IO threads only)" "--no-pool"

echo ""
echo "=== ALL DONE ==="
