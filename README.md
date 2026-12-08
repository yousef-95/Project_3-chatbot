# Relaybot - Phase 1

CS223 - Systems Programming

## Team Members

- Yousef Khaled Almutairi - Client, RIO and README
- Yousef Mohamed Abdelghani - Server and Makefile
- Mohammad Bader Alghanim - Chatbot and pipes

## Project Description

Relaybot is a small client-server chatbot that we wrote in C. The user types messages in the client, the client sends them to the server, and the bot answers using a list of ready answers. The bot can also run some Linux commands, but only the ones we allow.

## Project Files

- `server.c`: accepts client connections and passes the messages to the bot.
- `client.c`: connects to the server, sends what the user types and prints the reply.
- `chatbot.c` and `chatbot.h`: find the bot's answer and run the allowed commands.
- `rio.c` and `rio.h`: reliable reading and writing, plus the functions that send and receive messages.
- `responses.txt`: the questions and their answers, one per line as `Question|Answer`.
- `allowlist.conf`: the Linux commands the bot is allowed to run.
- `Makefile`: builds the project.
- `demo.sh`: runs a quick demo automatically.

## Build

```bash
make
```

This builds two programs: `relaybotd` (the server) and `relay` (the client).

## Run

`-Wall -Wextra` — Tells gcc to warn about potential mistakes (like unused variables, missing return values, or mismatched types) instead of hiding them.

Open a terminal and start the server:

```bash
./relaybotd 8080
```

Then open another terminal and start the client:

```bash
./relay localhost 8080
```

The client will ask you for a nickname first. After that you can start chatting. Type `quit` (or press Ctrl+D) when you want to leave.

To connect from another device on the same network, use the server's IP address instead of `localhost`.

## Protocol

The client and the server talk over TCP, and all reading and writing goes through RIO. Every message starts with a 4-byte length (in network byte order), and the text comes right after it. This way the receiver knows exactly how many bytes to read, so a message never gets cut in half or stuck to the next one. The longest message allowed is 4096 bytes.

How a session goes:

1. The client sends its nickname, and the server answers with a welcome message.
2. The client sends each message as `MSG <text>`.
3. The server answers with `REPLY <text>`, or `ERROR <reason>` if something is wrong.
4. When the user leaves, the client sends `QUIT` and closes the connection.

Normal messages are answered from `responses.txt`. If a message starts with `!`, it's treated as a Linux command. The bot only runs commands that are listed in `allowlist.conf`, and anything else gets "Command not allowed". Commands run using fork, exec and pipes, with a 5 second time limit.

After a client disconnects, the server keeps running and waits for the next one.

## Example

| Input | Reply |
| --- | --- |
| Hello | Hi |
| How are you | I am fine, thank you |
| !ls | List of files |
| !pwd | Current directory |
| !rm | Command not allowed |
| quit | Disconnected |

## Automatic Demo

```bash
chmod +x demo.sh
./demo.sh
```

The script builds the project, starts the server, tries some normal messages and commands, disconnects the client and then stops the server.

## Clean

```bash
make clean
```

## Testing Status

We tested basic chatting, allowed commands, blocked commands and disconnecting the client, and they all work. We still need to check commands with arguments, the timeout and the maximum message length.

## References

### RIO

- Book code (`csapp.c` / `csapp.h`): http://csapp.cs.cmu.edu/3e/code.html
- Byte order functions (`htonl`, `ntohl`): https://man7.org/linux/man-pages/man3/byteorder.3.html

### Client

- Beej's Guide to Network Programming: https://beej.us/guide/bgnet/
- `getaddrinfo` manual page: https://man7.org/linux/man-pages/man3/getaddrinfo.3.html
- `socket` manual page: https://man7.org/linux/man-pages/man2/socket.2.html
- `connect` manual page: https://man7.org/linux/man-pages/man2/connect.2.html

### Server

- `signal` manual page: https://man7.org/linux/man-pages/man2/signal.2.html
- `memset` manual page: https://man7.org/linux/man-pages/man3/memset.3.html
- Bryant, R. E., & O'Hallaron, D. R. *Computer Systems: A Programmer's Perspective* (CS:APP)
- CS223 Systems Programming lecture slides

### Chatbot

- `fork` manual page: https://man7.org/linux/man-pages/man2/fork.2.html
- `pipe` manual page: https://man7.org/linux/man-pages/man2/pipe.2.html
- `dup2` manual page: https://man7.org/linux/man-pages/man2/dup2.2.html
- `exec` manual page: https://man7.org/linux/man-pages/man3/exec.3.html
- `waitpid` manual page: https://man7.org/linux/man-pages/man2/wait.2.html
- `alarm` manual page: https://man7.org/linux/man-pages/man2/alarm.2.html
- `strtok` manual page: https://man7.org/linux/man-pages/man3/strtok.3.html
- `snprintf` manual page: https://man7.org/linux/man-pages/man3/snprintf.3.html
- GNU Bash manual: https://www.gnu.org/software/bash/manual/
- CS223 Systems Programming lecture slides

## LLM Usage

- `responses.txt`: Generated/expanded using an LLM (allowed under Project 3 rules).