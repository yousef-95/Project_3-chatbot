
#!/bin/bash

PORT=8080

cd "$(dirname "$0")"

echo "===== RELAYBOT PHASE 2 DEMO ====="

make || exit 1

./relaybotd "$PORT" &
SERVER_PID=$!

trap 'kill "$SERVER_PID" 2>/dev/null; wait "$SERVER_PID" 2>/dev/null' EXIT

sleep 2

if ! kill -0 "$SERVER_PID" 2>/dev/null; then
    echo "Server failed to start."
    exit 1
fi

# Client 1
(
    echo "Mohammad"
    sleep 2

    echo "Hello"
    sleep 2

    echo "!ls -la"
    sleep 2

    echo "!wc -l responses.txt"
    sleep 2

    echo "!sleep 10"
    sleep 7

    echo "/mode human"
    sleep 2

    echo "/pair Yousef"
    sleep 4

    echo "Hello Yousef!"
    sleep 4

    echo "quit"

) | ./relay localhost "$PORT" | sed -u 's/^/[Client 1] /' &

CLIENT1=$!

# Client 2
(
    echo "Yousef"
    sleep 4

    echo "How are you"
    sleep 2

    echo "!pwd"
    sleep 2

    echo "!whoami"
    sleep 2

    echo "!rm"
    sleep 2

    echo "/mode human"
    sleep 7

    echo "/accept"
    sleep 5

    echo "Hello Mohammad!"
    sleep 5

    echo "/mode bot"
    sleep 2

    echo "Hello"
    sleep 2

    echo "quit"

) | ./relay localhost "$PORT" | sed -u 's/^/[Client 2] /' &

CLIENT2=$!

wait "$CLIENT1"
wait "$CLIENT2"

echo "===== DEMO COMPLETED ====="
