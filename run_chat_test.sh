#!/bin/bash
BIN=/home/xd/code/MuduoChatServer/bin
DBPASS=123456

echo "=== CHAT benchmark (30 conc, 100 total) ==="
fuser -k 6000/tcp 2>/dev/null; sleep 1
mysql -u root -p$DBPASS chat -e "UPDATE user SET state=0 WHERE state=1;" 2>/dev/null
$BIN/ChatServer 127.0.0.1 6000 > /tmp/srv3.log 2>&1 & sleep 3
$BIN/ChatBench --ip 127.0.0.1 --port 6000 --scenario chat --concurrency 30 --total 100 --repeat 3 2>/dev/null | grep -E "QPS:|Success:|Failures:|P50:|P95:|P99:|chat_|connect"
pgrep ChatServer && echo "[CHAT: SERVER OK]" || echo "[CHAT: SERVER DEAD]"

fuser -k 6000/tcp 2>/dev/null; sleep 1
mysql -u root -p$DBPASS chat -e "UPDATE user SET state=0 WHERE state=1;" 2>/dev/null

echo "=== GROUPCHAT benchmark (30 conc, 100 total) ==="
$BIN/ChatServer 127.0.0.1 6000 > /tmp/srv3.log 2>&1 & sleep 3
$BIN/ChatBench --ip 127.0.0.1 --port 6000 --scenario groupchat --concurrency 30 --total 100 2>/dev/null | grep -E "QPS:|Success:|Failures:|P50:|P95:|P99:|group_|connect"
pgrep ChatServer && echo "[GROUPCHAT: SERVER OK]" || echo "[GROUPCHAT: SERVER DEAD]"
fuser -k 6000/tcp 2>/dev/null
