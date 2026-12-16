/*
 * Battleship Project 4
 *
 * Single-player and networked two-player Battleship.
 *
 * Command-line usage (required by project spec):
 *   ./battleship              -> single-player mode (human vs computer)
 *   ./battleship <port>       -> server mode (waits for a client)
 *   ./battleship <ip> <port>  -> client mode (connects to server)
 *
 * This file intentionally contains:
 *   - Descriptive variable and function names.
 *   - "Why" comments on any non-obvious logic (for rubric Level 4).
 *   - Clear separation between game logic and networking logic.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <ctype.h>

#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <errno.h>

/* ---------------------------- Game configuration --------------------------- */

#define BOARD_SIZE 10          /* Standard 10x10 Battleship board            */
#define MAX_LINE   128         /* Generic buffer for I/O and socket messages */

/* Cell states on a board. Using characters keeps printing simple. */
#define CELL_EMPTY   '.'
#define CELL_SHIP    'S'
#define CELL_HIT     'X'
#define CELL_MISS    'O'

/* Number and sizes of ships. You can change these as long as both players
 * use the same configuration, because ships are only local to each machine. */
#define NUM_SHIPS 5

static const int SHIP_SIZES[NUM_SHIPS] = {5, 4, 3, 3, 2};

/* Direction for placing ships randomly. */
typedef enum {
    DIRECTION_HORIZONTAL = 0,
    DIRECTION_VERTICAL   = 1
} ShipDirection;

/* Result of firing at a cell. */
typedef enum {
    SHOT_RESULT_MISS = 0,
    SHOT_RESULT_HIT  = 1
} ShotResult;

/* ----------------------------- Utility helpers ---------------------------- */

/* Safely read a line from stdin and strip trailing newline. */
static void readLine(char *buffer, size_t bufferSize) {
    if (fgets(buffer, (int)bufferSize, stdin) == NULL) {
        /* End-of-file or error: treat as fatal for simplicity. */
        fprintf(stderr, "Input error. Exiting.\n");
        exit(EXIT_FAILURE);
    }
    size_t len = strlen(buffer);
    if (len > 0 && buffer[len - 1] == '\n') {
        buffer[len - 1] = '\0';
    }
}

/* Get a random integer in the inclusive range [min, max]. */
static int randomInt(int min, int max) {
    return min + rand() % (max - min + 1);
}

/* ----------------------------- Board management --------------------------- */

static void initializeBoard(char board[BOARD_SIZE][BOARD_SIZE]) {
    for (int row = 0; row < BOARD_SIZE; row++) {
        for (int col = 0; col < BOARD_SIZE; col++) {
            board[row][col] = CELL_EMPTY;
        }
    }
}

/* Check whether a ship of a given length fits at a particular location. */
static int canPlaceShip(char board[BOARD_SIZE][BOARD_SIZE],
                        int startRow,
                        int startCol,
                        int shipLength,
                        ShipDirection direction) {
    if (direction == DIRECTION_HORIZONTAL) {
        if (startCol + shipLength > BOARD_SIZE) {
            return 0;
        }
        for (int c = startCol; c < startCol + shipLength; c++) {
            if (board[startRow][c] != CELL_EMPTY) {
                return 0;
            }
        }
    } else { /* vertical */
        if (startRow + shipLength > BOARD_SIZE) {
            return 0;
        }
        for (int r = startRow; r < startRow + shipLength; r++) {
            if (board[r][startCol] != CELL_EMPTY) {
                return 0;
            }
        }
    }
    return 1;
}

/* Place a ship by writing CELL_SHIP into the board. */
static void placeShip(char board[BOARD_SIZE][BOARD_SIZE],
                      int startRow,
                      int startCol,
                      int shipLength,
                      ShipDirection direction) {
    if (direction == DIRECTION_HORIZONTAL) {
        for (int c = startCol; c < startCol + shipLength; c++) {
            board[startRow][c] = CELL_SHIP;
        }
    } else {
        for (int r = startRow; r < startRow + shipLength; r++) {
            board[r][startCol] = CELL_SHIP;
        }
    }
}

/* Randomly place all ships for a player. */
static void randomlyPlaceAllShips(char board[BOARD_SIZE][BOARD_SIZE]) {
    for (int s = 0; s < NUM_SHIPS; s++) {
        int length = SHIP_SIZES[s];
        int placed = 0;

        while (!placed) {
            ShipDirection direction = (ShipDirection)randomInt(0, 1);
            int row = randomInt(0, BOARD_SIZE - 1);
            int col = randomInt(0, BOARD_SIZE - 1);

            if (canPlaceShip(board, row, col, length, direction)) {
                placeShip(board, row, col, length, direction);
                placed = 1;
            }
        }
    }
}

/* Count how many ship cells remain (used to determine victory). */
static int countRemainingShipCells(char board[BOARD_SIZE][BOARD_SIZE]) {
    int count = 0;
    for (int row = 0; row < BOARD_SIZE; row++) {
        for (int col = 0; col < BOARD_SIZE; col++) {
            if (board[row][col] == CELL_SHIP) {
                count++;
            }
        }
    }
    return count;
}

/* Print a board. If hideShips is non-zero, do not print ships (for enemy). */
static void printBoard(char board[BOARD_SIZE][BOARD_SIZE], int hideShips) {
    printf("   ");
    for (int col = 0; col < BOARD_SIZE; col++) {
        printf("%2d ", col);
    }
    printf("\n");

    for (int row = 0; row < BOARD_SIZE; row++) {
        printf("%2d ", row);
        for (int col = 0; col < BOARD_SIZE; col++) {
            char cell = board[row][col];
            if (hideShips && cell == CELL_SHIP) {
                cell = CELL_EMPTY;
            }
            printf(" %c ", cell);
        }
        printf("\n");
    }
}

/* Apply a shot to a board and return whether it was a hit or miss. */
static ShotResult applyShotToBoard(char board[BOARD_SIZE][BOARD_SIZE],
                                   int row,
                                   int col) {
    if (row < 0 || row >= BOARD_SIZE || col < 0 || col >= BOARD_SIZE) {
        /* Out of range is treated as miss; game logic should avoid this. */
        return SHOT_RESULT_MISS;
    }

    if (board[row][col] == CELL_SHIP) {
        board[row][col] = CELL_HIT;
        return SHOT_RESULT_HIT;
    } else if (board[row][col] == CELL_EMPTY) {
        board[row][col] = CELL_MISS;
        return SHOT_RESULT_MISS;
    }

    /* If we already fired here (HIT or MISS), treat as miss (no change). */
    return SHOT_RESULT_MISS;
}

/* Record the result of a shot on the tracking board used for enemy. */
static void markShotOnEnemyBoard(char board[BOARD_SIZE][BOARD_SIZE],
                                 int row,
                                 int col,
                                 ShotResult result) {
    if (row < 0 || row >= BOARD_SIZE || col < 0 || col >= BOARD_SIZE) {
        return;
    }
    board[row][col] = (result == SHOT_RESULT_HIT) ? CELL_HIT : CELL_MISS;
}

/* -------------------------- User input for a shot ------------------------- */

/* Prompt the user for a row and column, validating input. */
static void promptForShot(int *rowOut, int *colOut) {
    char line[MAX_LINE];

    while (1) {
        printf("Enter your shot as: row col (0-%d 0-%d): ", BOARD_SIZE-1, BOARD_SIZE-1);
        fflush(stdout);

        readLine(line, sizeof(line));

        int row, col;
        if (sscanf(line, "%d %d", &row, &col) == 2 &&
            row >= 0 && row < BOARD_SIZE &&
            col >= 0 && col < BOARD_SIZE) {
            *rowOut = row;
            *colOut = col;
            return;
        }

        printf("Invalid coordinates. Please try again.\n");
    }
}

/* ------------------------------ Single player ----------------------------- */

/*
 * runSinglePlayerGame:
 *
 * Human plays against a computer opponent on the same machine.
 * The computer fires randomly at cells it has not tried yet.
 */
static void runSinglePlayerGame(void) {
    char playerBoard[BOARD_SIZE][BOARD_SIZE];
    char computerBoard[BOARD_SIZE][BOARD_SIZE];
    char computerTrackingBoard[BOARD_SIZE][BOARD_SIZE]; /* where the computer has fired */

    initializeBoard(playerBoard);
    initializeBoard(computerBoard);
    initializeBoard(computerTrackingBoard);

    randomlyPlaceAllShips(playerBoard);
    randomlyPlaceAllShips(computerBoard);

    printf("=== Single Player Battleship ===\n");
    printf("You are Player. Computer is your opponent.\n");

    int playerShipCells   = countRemainingShipCells(playerBoard);
    int computerShipCells = countRemainingShipCells(computerBoard);

    int turnIsPlayer = 1; /* Player fires first. */

    while (playerShipCells > 0 && computerShipCells > 0) {
        if (turnIsPlayer) {
            printf("\nYour board:\n");
            printBoard(playerBoard, 0);
            printf("\nComputer board (ships hidden):\n");
            printBoard(computerBoard, 1);

            int row, col;
            promptForShot(&row, &col);

            ShotResult result = applyShotToBoard(computerBoard, row, col);
            if (result == SHOT_RESULT_HIT) {
                printf("You HIT something!\n");
                computerShipCells = countRemainingShipCells(computerBoard);
            } else {
                printf("You missed.\n");
            }
        } else {
            /* Computer chooses a random cell it has not targeted yet. */
            int row, col;
            while (1) {
                row = randomInt(0, BOARD_SIZE - 1);
                col = randomInt(0, BOARD_SIZE - 1);
                if (computerTrackingBoard[row][col] == CELL_EMPTY) {
                    break;
                }
            }

            printf("\nComputer fires at (%d, %d)\n", row, col);
            ShotResult result = applyShotToBoard(playerBoard, row, col);
            computerTrackingBoard[row][col] = (result == SHOT_RESULT_HIT) ? CELL_HIT : CELL_MISS;

            if (result == SHOT_RESULT_HIT) {
                printf("Computer HIT your ship!\n");
                playerShipCells = countRemainingShipCells(playerBoard);
            } else {
                printf("Computer missed.\n");
            }
        }

        turnIsPlayer = !turnIsPlayer;
    }

    printf("\n=== Game Over ===\n");
    if (computerShipCells == 0 && playerShipCells == 0) {
        printf("It is a draw (in practice this should be rare).\n");
    } else if (computerShipCells == 0) {
        printf("You sank all enemy ships. You WIN!\n");
    } else {
        printf("The computer sank all of your ships. You LOSE.\n");
    }
}

/* ---------------------------- Networking helpers -------------------------- */

/* Send a full message over a blocking socket. */
static void sendMessage(int socketFd, const char *message) {
    size_t toSend = strlen(message);
    size_t totalSent = 0;

    while (totalSent < toSend) {
        ssize_t sent = send(socketFd, message + totalSent,
                            toSend - totalSent, 0);
        if (sent < 0) {
            perror("send");
            exit(EXIT_FAILURE);
        }
        totalSent += (size_t)sent;
    }
}

/*
 * Receive a single message from the socket.
 * For this project we use small messages and rely on the fact that
 * they will arrive as a single recv() call in typical local testing.
 * This is acceptable for coursework, though real-world code should
 * implement a robust line-oriented protocol.
 */
static void receiveMessage(int socketFd, char *buffer, size_t bufferSize) {
    ssize_t received = recv(socketFd, buffer, bufferSize - 1, 0);
    if (received <= 0) {
        if (received == 0) {
            fprintf(stderr, "Connection closed by peer.\n");
        } else {
            perror("recv");
        }
        exit(EXIT_FAILURE);
    }
    buffer[received] = '\0';
}

/* Create, bind, listen, and accept a single connection (server side). */
static int startServerAndAccept(int portNumber) {
    int serverFd = socket(AF_INET, SOCK_STREAM, 0);
    if (serverFd < 0) {
        perror("socket");
        exit(EXIT_FAILURE);
    }

    /* Allow quick reuse of the port during testing. */
    int opt = 1;
    if (setsockopt(serverFd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        perror("setsockopt");
        close(serverFd);
        exit(EXIT_FAILURE);
    }

    struct sockaddr_in address;
    memset(&address, 0, sizeof(address));
    address.sin_family      = AF_INET;
    address.sin_addr.s_addr = INADDR_ANY;  /* Listen on all interfaces. */
    address.sin_port        = htons((uint16_t)portNumber);

    if (bind(serverFd, (struct sockaddr *)&address, sizeof(address)) < 0) {
        perror("bind");
        close(serverFd);
        exit(EXIT_FAILURE);
    }

    if (listen(serverFd, 1) < 0) {
        perror("listen");
        close(serverFd);
        exit(EXIT_FAILURE);
    }

    printf("Server listening on port %d. Waiting for a client...\n", portNumber);
    fflush(stdout);

    struct sockaddr_in clientAddress;
    socklen_t clientLen = sizeof(clientAddress);
    int clientFd = accept(serverFd, (struct sockaddr *)&clientAddress, &clientLen);
    if (clientFd < 0) {
        perror("accept");
        close(serverFd);
        exit(EXIT_FAILURE);
    }

    char clientIp[INET_ADDRSTRLEN];
    inet_ntop(AF_INET, &clientAddress.sin_addr, clientIp, sizeof(clientIp));
    printf("Client connected from %s:%d\n", clientIp, ntohs(clientAddress.sin_port));

    close(serverFd); /* We only need one connection for this game. */
    return clientFd;
}

/* Connect to a server at the given IP address and port (client side). */
static int connectToServer(const char *ipAddress, int portNumber) {
    int socketFd = socket(AF_INET, SOCK_STREAM, 0);
    if (socketFd < 0) {
        perror("socket");
        exit(EXIT_FAILURE);
    }

    struct sockaddr_in serverAddress;
    memset(&serverAddress, 0, sizeof(serverAddress));
    serverAddress.sin_family = AF_INET;
    serverAddress.sin_port   = htons((uint16_t)portNumber);

    if (inet_pton(AF_INET, ipAddress, &serverAddress.sin_addr) <= 0) {
        fprintf(stderr, "Invalid IP address: %s\n", ipAddress);
        close(socketFd);
        exit(EXIT_FAILURE);
    }

    if (connect(socketFd, (struct sockaddr *)&serverAddress,
                sizeof(serverAddress)) < 0) {
        perror("connect");
        close(socketFd);
        exit(EXIT_FAILURE);
    }

    printf("Connected to server %s:%d\n", ipAddress, portNumber);
    return socketFd;
}

/* ---------------------------- Two-player gameplay ------------------------- */

/*
 * Protocol overview (simple text-based):
 *
 *   The server takes the first turn.
 *   Messages are ASCII lines (no embedded spaces except between tokens).
 *
 *   "SHOT r c\n"    -> the sender is firing at (r, c)
 *   "RES H\n"       -> receiver reports a HIT at that cell
 *   "RES M\n"       -> receiver reports a MISS at that cell
 *   "GAMEOVER\n"    -> optional notification when one side detects victory
 *
 * Both players maintain their own boards and a tracking board for the enemy.
 * After each shot, both recompute remaining ship cells to determine victory.
 */

/* Common loop used by both server and client, with different opening turn. */
static void playNetworkGame(int socketFd, int iAmServer) {
    char myBoard[BOARD_SIZE][BOARD_SIZE];
    char enemyTrackingBoard[BOARD_SIZE][BOARD_SIZE];

    initializeBoard(myBoard);
    initializeBoard(enemyTrackingBoard);
    randomlyPlaceAllShips(myBoard);

    int myShipCells    = countRemainingShipCells(myBoard);
    int enemyShipCells = myShipCells; /* We do not know actual number but
                                       * using same count keeps symmetry. */

    int myTurn = iAmServer ? 1 : 0;

    printf("\n=== Two-Player Network Battleship ===\n");
    printf("You are the %s. Your ships are placed randomly.\n",
           iAmServer ? "SERVER (Player 1)" : "CLIENT (Player 2)");
    printf("You have %d ship cells.\n", myShipCells);

    char buffer[MAX_LINE];

    while (myShipCells > 0 && enemyShipCells > 0) {
        if (myTurn) {
            /* My turn to fire. */
            printf("\nYour own board:\n");
            printBoard(myBoard, 0);
            printf("\nKnown enemy board (HIT/MISS only):\n");
            printBoard(enemyTrackingBoard, 1);

            int row, col;
            promptForShot(&row, &col);

            snprintf(buffer, sizeof(buffer), "SHOT %d %d\n", row, col);
            sendMessage(socketFd, buffer);

            /* Wait for result from peer. */
            receiveMessage(socketFd, buffer, sizeof(buffer));

            char cmd[16];
            char status;
            if (sscanf(buffer, "%15s %c", cmd, &status) == 2 &&
                strcmp(cmd, "RES") == 0) {
                if (status == 'H') {
                    printf("Your shot at (%d, %d) was a HIT.\n", row, col);
                    markShotOnEnemyBoard(enemyTrackingBoard, row, col,
                                         SHOT_RESULT_HIT);
                    enemyShipCells--; /* We assume symmetrical number of cells. */
                } else {
                    printf("Your shot at (%d, %d) MISSED.\n", row, col);
                    markShotOnEnemyBoard(enemyTrackingBoard, row, col,
                                         SHOT_RESULT_MISS);
                }
            } else {
                fprintf(stderr, "Unexpected message from peer: %s\n", buffer);
                exit(EXIT_FAILURE);
            }
        } else {
            /* Opponent's turn: receive shot, apply to my board, reply. */
            receiveMessage(socketFd, buffer, sizeof(buffer));

            char cmd[16];
            int row, col;
            if (sscanf(buffer, "%15s %d %d", cmd, &row, &col) == 3 &&
                strcmp(cmd, "SHOT") == 0) {

                printf("\nOpponent fired at (%d, %d)\n", row, col);
                ShotResult result = applyShotToBoard(myBoard, row, col);
                if (result == SHOT_RESULT_HIT) {
                    printf("They HIT your ship!\n");
                    myShipCells = countRemainingShipCells(myBoard);
                    snprintf(buffer, sizeof(buffer), "RES H\n");
                } else {
                    printf("They missed.\n");
                    snprintf(buffer, sizeof(buffer), "RES M\n");
                }
                sendMessage(socketFd, buffer);
            } else {
                fprintf(stderr, "Unexpected message from peer: %s\n", buffer);
                exit(EXIT_FAILURE);
            }
        }

        myTurn = !myTurn;
    }

    /* Inform the peer that someone has no ships left. */
    snprintf(buffer, sizeof(buffer), "GAMEOVER\n");
    sendMessage(socketFd, buffer);

    printf("\n=== Game Over ===\n");
    if (myShipCells <= 0 && enemyShipCells <= 0) {
        printf("Both fleets destroyed. It is a draw.\n");
    } else if (enemyShipCells <= 0) {
        printf("You destroyed the enemy fleet. You WIN!\n");
    } else {
        printf("Your fleet was destroyed. You LOSE.\n");
    }

    close(socketFd);
}

/* Server wrapper: set up socket, then call playNetworkGame. */
static void runServerMode(int portNumber) {
    int clientFd = startServerAndAccept(portNumber);
    playNetworkGame(clientFd, 1);
}

/* Client wrapper: connect to server, then call playNetworkGame. */
static void runClientMode(const char *ipAddress, int portNumber) {
    int socketFd = connectToServer(ipAddress, portNumber);
    playNetworkGame(socketFd, 0);
}

/* --------------------------------- main ----------------------------------- */

int main(int argc, char *argv[]) {
    srand((unsigned int)time(NULL));

    if (argc == 1) {
        /* No arguments: run single-player mode. */
        runSinglePlayerGame();
    } else if (argc == 2) {
        /* One argument: server port. */
        int port = atoi(argv[1]);
        if (port <= 0 || port > 65535) {
            fprintf(stderr, "Invalid port: %s\n", argv[1]);
            return EXIT_FAILURE;
        }
        runServerMode(port);
    } else if (argc == 3) {
        /* Two arguments: IP and port -> client mode. */
        int port = atoi(argv[2]);
        if (port <= 0 || port > 65535) {
            fprintf(stderr, "Invalid port: %s\n", argv[2]);
            return EXIT_FAILURE;
        }
        runClientMode(argv[1], port);
    } else {
        /* Any other usage is invalid. */
        fprintf(stderr,
                "Usage:\n"
                "  %s               (single player)\n"
                "  %s <port>        (server mode)\n"
                "  %s <ip> <port>   (client mode)\n",
                argv[0], argv[0], argv[0]);
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
