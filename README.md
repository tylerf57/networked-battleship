# Networked Battleship

A command-line C course project with randomized ship placement and turn-based play against the computer or another player over TCP.

## Play on macOS or Linux

```sh
cc -Wall -Wextra battleship.c -o battleship
./battleship
```

For two players on the same computer, start the server with `./battleship 5050` and connect from a second terminal using `./battleship 127.0.0.1 5050`. For a trusted local network, substitute the server's IPv4 address.
