#!/bin/bash

echo "Building the project..."
make

echo "Starting the server..."
./relaybotd 8080 &
pid=$!

sleep 1

echo "Starting the client..."
echo "Testing chatbot and Linux commands..."

printf "demo\nHello\nHow are you\n!ls\n!pwd\n!rm\nquit\n" | ./relay localhost 8080

echo "Stopping the server..."
kill $pid

echo "Demo completed."
