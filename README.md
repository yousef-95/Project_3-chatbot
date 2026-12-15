# Relaybot - Phase 2

CS223 - Systems Programming

## Team Members

- Yousef Khaled Almutairi - Client, RIO and README
- Yousef Mohamed Abdelghani - Server and Makefile
- Mohammad Bader Alghanim - Chatbot, pipes and LLM

## Project Description

Relaybot is a terminal chatbot written in C that many users can use at the same time. Each user runs the client, connects to the server, and picks a nickname. From there they can talk to the bot, which answers from a list of ready answers, run some allowed Linux commands, pair up with another user for a private chat, or ask Gemini a question.

Phase 1 built the protocol, the bot and the command runner. Phase 2 added several clients at once, human chat with invites, logging and the Gemini command.

## Project Files

- `server.c`: accepts clients and gives each one its own thread. Handles modes, pairing and logging.
- `client.c`: connects to the server. One thread reads the keyboard and sends, another receives and prints.
- `rio.c` and `rio.h`: reliable reading and writing, plus `send_msg` and `recv_msg` for length-prefixed messages.
- `chatbot.c` and `chatbot.h`: handle predefined replies and allowed commands using child processes and pipes.
- `llm.c` and `llm.h`: send a question to Gemini over HTTPS using libcurl and cJSON.
- `responses.txt`: the bot's questions and answers, one per line as `Question|Answer`.
- `allowlist.conf`: the Linux commands the bot is allowed to run.
- `Makefile`: builds the project.
- `demo.sh`: runs a quick demo automatically.
- `demo2.sh`: runs the Phase 2 demo with two concurrent clients.

## Requirements

The server needs libcurl and cJSON. Install them once:

```bash
sudo apt update
sudo apt install libcurl4-openssl-dev libcjson-dev
```

## Build

```bash
make
```

This builds two programs: `relaybotd` (the server) and `relay` (the client). We compile with `-Wall -Wextra` so gcc warns about possible mistakes, and with `-pthread` because both programs use threads.

## Run

Start the server in one terminal:

```bash
./relaybotd 8080
```

Then start a client in another terminal. You can open as many clients as you want:

```bash
./relay localhost 8080
```

If you leave out the port, the client uses 8080. If you only type a number, like `./relay 8888`, the client tells you the host is missing.

The client asks for a nickname first. After that you can start chatting. Type `quit` (or press Ctrl+D) to leave.

### Gemini key

The `/llm` command needs a Gemini API key on the server machine. Set it before starting the server:

```bash
export GEMINI_API_KEY="your key"
```

Never put the key in the code or push it to GitHub. Without the key everything else still works, and `/llm` just says the key is missing.

### Two devices

To connect from another device on the same network, use the server's IP address instead of `localhost`. If the server runs inside WSL, the other device can't reach it directly. On the server machine, open PowerShell as Administrator and forward the port to WSL (use the address from `ip a` inside WSL):

```
netsh interface portproxy add v4tov4 listenport=8080 listenaddress=0.0.0.0 connectport=8080 connectaddress=<WSL IP>
New-NetFirewallRule -DisplayName "relaybot" -Direction Inbound -Protocol TCP -LocalPort 8080 -Action Allow
```

Then connect with the Windows IP address from `ipconfig`.

## Protocol

The client and the server talk over TCP. TCP sends data as one stream and doesn't keep message boundaries, so a message could arrive in pieces or stuck to the next one. To avoid this, every message starts with a 4-byte length (in network byte order), and the text comes right after it:

```
[length][text]
```

`send_msg` writes the length and then the text. `recv_msg` reads the length first, then reads exactly that many bytes. Both are built on Rio (`rio_writen` and `rio_readn`), which keeps reading or writing until every byte is transferred, even if a call is interrupted or only moves part of the data. The longest message allowed is 4096 bytes.

How a session goes:

1. The client sends its nickname, and the server answers with a welcome message.
2. The client sends each message as `MSG <text>`.
3. The server answers with `REPLY <text>`, or `ERROR <reason>` if something is wrong.
4. When the user leaves, the client sends `QUIT` and closes the connection.
5. In Human mode, messages between paired users are forwarded as `[<nickname>]: <text>`.

## Client Design

The client uses two threads:

- **Main thread:** reads what the user types and sends it to the server.
- **Receiver thread:** waits for the server all the time and prints whatever arrives.

We need the second thread because reading from the keyboard blocks the program. In phase 1 the client only read from the server after the user typed something, so pair invites and partner messages showed up late. With the receiver thread they appear right away.

Only the receiver thread reads from the socket, and only the main thread writes to it, so the two threads never get in each other's way. The receiver thread starts after the welcome message, so there's never more than one thread reading.

The client also ignores `SIGPIPE`, so it doesn't crash if the server goes down. It prints a message and exits instead. When the user quits, a flag tells the receiver thread not to report a false "server closed" error.

## Server Design

`main()` initializes the bot files, `libcurl`, and the listening TCP socket (`SO_REUSEADDR` enabled, `SIGPIPE` ignored), then loops on `accept()`. For each incoming client, it assigns an empty slot in `client[MAX_CLIENT]` (up to 10 concurrent users) and spawns a detached `pthread` (`handle_client`) so `accept()` never blocks.

Each `client_t` entry stores `fd`, `active`, `nickname`, `mode` (`MODE_BOT` or `MODE_HUMAN`), `partner_fd`, and `pending_from_fd` (and rejects duplicate nicknames). Three mutexes keep the server thread-safe:
- `client_mutex`: protects reading and updating `client[]`.
- `send_mutex`: wraps `send_msg` in `safe_send_msg` so two threads never mix frames on the same socket.
- `log_mutex`: protects thread-safe appends to `server.log`.

Users start in Bot mode, must run `/mode human` before `/pair <user>`, and link only after `/accept` (or decline with `/reject`). On `quit` or sudden `Ctrl+C` disconnect, `handle_client` unpairs any partner, notifies them they are back in Bot mode, clears pending invites, logs the disconnect, and frees the slot without crashing the server.

## Chatbot Design

The responses and command allowlist are loaded once at startup. Normal messages are matched against the predefined questions in `responses.txt`, which was expanded to 30 entries in Phase 2.

For each bot request, `fork()` creates a child process. Two pipes carry the request and reply between the parent and child. For Linux commands, a separate child process executes the command, and a third pipe captures its output.

Phase 2 uses `strtok_r()` to split commands into arguments and `execvp()` to execute them without invoking a shell. `dup2()` redirects standard output and standard error into the output pipe. `alarm(5)` enforces the five-second command timeout, and `waitpid()` collects the child status.

### Allowed Linux commands

The allowlist contains `ls`, `pwd`, `echo`, `cat`, `wc`, `head`, `tail`, `ps`, `sleep`, `date` and `whoami`. Arguments are validated before execution. File-reading commands are restricted to `responses.txt`, and unsupported commands are rejected.

### LLM Design

`llm_reply()` reads the Gemini API key from the server environment, builds a JSON request using cJSON, sends it over HTTPS using libcurl and extracts the reply text from the JSON response. The client does not need an API key.

## Commands

| Command | What it does |
| --- | --- |
| `Hello` | Normal text gets an answer from `responses.txt` |
| `!date` | Runs an allowed Linux command (5 second limit) |
| `!ls -la` | Lists files using supported command arguments |
| `!wc -l responses.txt` | Counts newline characters in the responses file |
| `!sleep 10` | Demonstrates the five-second timeout |
| `/pair <user>` | Invites another user to chat (requires `/mode human` first) |
| `/accept` | Accepts an invite |
| `/reject` | Rejects an invite |
| `/mode bot` | Goes back to the bot and ends the chat |
| `/mode human` | Switches to human mode |
| `/llm <question>` | Asks Gemini a question |
| `quit` | Leaves the server |

## Example

| Input | Reply |
| --- | --- |
| Hello | Hi |
| How are you | I am fine, thank you |
| !pwd | Current directory |
| !rm | Command not allowed |
| !sleep 10 | Command timed out |
| /pair Ali | Invite sent to Ali |
| quit | Disconnected |

## Automatic Demo

```bash
chmod +x demo.sh
./demo.sh
```

The script builds the project, starts the server, tries some normal messages and commands, disconnects the client and then stops the server.

For the Phase 2 automated demo:

```bash
chmod +x demo2.sh
./demo2.sh
```

This script starts two clients and demonstrates predefined replies, command arguments, blocked commands, the timeout, human pairing, message exchange and switching back to bot mode. It stops the server when finished. Gemini is not included in this automated demo.

## Clean

```bash
make clean
```

## Testing Status

We tested bot replies, allowed and blocked commands, command arguments, the timeout, several clients at the same time, pairing with accept and reject, and disconnecting. We also connected two laptops over the same network. `/llm` works when a valid Gemini key is set.

## References

### RIO

- Book code (`csapp.c` / `csapp.h`): http://csapp.cs.cmu.edu/3e/code.html
- Byte order functions (`htonl`, `ntohl`): https://man7.org/linux/man-pages/man3/byteorder.3.html

### Client

- Beej's Guide to Network Programming: https://beej.us/guide/bgnet/
- `getaddrinfo` manual page: https://man7.org/linux/man-pages/man3/getaddrinfo.3.html
- `socket` manual page: https://man7.org/linux/man-pages/man2/socket.2.html
- `connect` manual page: https://man7.org/linux/man-pages/man2/connect.2.html
- `pthread_create` manual page: https://man7.org/linux/man-pages/man3/pthread_create.3.html

### Server

- `signal` manual page: https://man7.org/linux/man-pages/man2/signal.2.html
- `memset` manual page: https://man7.org/linux/man-pages/man3/memset.3.html
- `pthread_create` manual page: https://man7.org/linux/man-pages/man3/pthread_create.3.html
- `pthread_detach` manual page: https://man7.org/linux/man-pages/man3/pthread_detach.3.html
- `pthread_mutex_init` manual page: https://man7.org/linux/man-pages/man3/pthread_mutex_init.3.html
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
strtok_r manual page: https://man7.org/linux/man-pages/man3/strtok.3.html

### LLM Integration

- Google Gemini API Documentation: https://ai.google.dev/gemini-api/docs
- Gemini API Keys: https://ai.google.dev/gemini-api/docs/api-key
- libcurl Documentation: https://curl.se/libcurl/c/
- cJSON Library: https://github.com/DaveGamble/cJSON
- getenv manual page: https://man7.org/linux/man-pages/man3/getenv.3.html
- 
## LLM Usage
- `responses.txt`: generated and expanded using an LLM (allowed under Project 3 rules).
- `llm.c` / `llm.h`: the Gemini API integration was written with LLM assistance.
