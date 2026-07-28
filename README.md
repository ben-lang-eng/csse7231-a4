# uqchessclient / uqchessserver

A networked chess system written in C for POSIX Linux: a multithreaded server
that mediates games between clients and a chess engine, and a client that plays
over a TCP socket.

Developed for CSSE7231 (Computer Systems Principles & Programming) at the
University of Queensland, Semester 2 2024.

## Overview

- **`uqchessserver`** — a multithreaded TCP server. It launches the
  [Stockfish](https://stockfishchess.org/) chess engine as a child process and
  communicates with it over pipes (UCI protocol), accepts client connections on a
  socket, and handles each client in its own thread with synchronised access to
  shared engine and game state.
- **`uqchessclient`** — a command-line client. It connects to the server on a
  given port and lets the user play via text commands. Because either side may
  send a message at any time, the client uses two threads — one reading the user's
  `stdin`, one reading the network socket — to handle the asynchronous protocol.

The client is deliberately "thin": it does not implement chess rules; the server
and engine own the game state.

## Concepts demonstrated

POSIX TCP sockets (both client and server sides), multithreading (`pthread`) with
mutex synchronisation, spawning and communicating with a child process (Stockfish)
over pipes, an asynchronous request/response network protocol, and signal-safe
resource cleanup.

## Build

```
make
```

Produces the `uqchessserver` and `uqchessclient` executables. The server requires
[Stockfish](https://stockfishchess.org/) installed and on `PATH`.

## Usage

```
# start the server (prints the port it is listening on)
./uqchessserver [--listenOn port] [--max maxClients]

# connect a client to that port
./uqchessclient port [--versus machine|human] [--col black|white]
```

Client commands (typed on `stdin`): `newgame`, `move <from><to>` (e.g.
`move e2e4`), `hint`, `possible`, `print`, `resign`, `quit`.

## Notes

- University coursework, published after the course's result-embargo period.
- `readline.c` / `readline.h` are small helper utilities provided by the course.
- Commit history was migrated from the original UQ Subversion repository to Git.
