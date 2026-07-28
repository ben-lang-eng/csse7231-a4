#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <netdb.h>
#include <unistd.h>
#include <pthread.h>
#include "readline.h"

// Exit codes.
const int statusSuccess = 0;
const int statusServerClosed = 3;
const int statusInvalidCmdArgs = 5;
const int statusPortCheckFail = 18;
const int statusUnexpectedSysCall = 99;

// stdout messages.
const char* const welcomeMessage
        = "Welcome to UQChessClient - written by Benjamin Lang\n";

// stderror messages.
const char* const serverClosedError
        = "uqchessclient: server connection closed\n";
const char* const invalidCmdArgsError
        = "Usage: uqchessclient port [--versus machine|human]"
          " [--col black|white]\n";
const char* const portCheckError
        = "uqchessclient: can't connect to port \"%s\"\n";
const char* const invalidCommandError = "Try again - command is not valid\n";
const char* const notInProgressError
        = "Invalid command - game is not in progress\n";
const char* const notYourTurnError
        = "Command is not valid - it\'s not your turn\n";

// Command line arguments.
const char* const versusArg = "--versus";
const char* const colourArg = "--col";
const char* const whiteArg = "white";
const char* const blackArg = "black";
const char* const machineArg = "machine";
const char* const humanArg = "human";

// Other command line argument handling constants.
const int minReqCmdArgs = 2;
const int maxPossibleCmdArgs = 6;
const int firstCmdArgIndex = 1;
const int firstOptionalIndex = 2;
const int secondOptionalIndex = 4;

// Port checking global constants.
const char* const localhost = "localhost";

// User input checking global constants.
const char* const newgameInput = "newgame";
const char* const printInput = "print";
const char* const hintInput = "hint";
const char* const possibleInput = "possible";
const char* const moveInput = "move ";
const int lenMoveInput = 4;
const int minLenMoveCoord = 4;
const int maxLenMoveCoord = 5;
const char* const resignInput = "resign";
const char* const quitInput = "quit";

// Messages to be sent to the server.
const char* const startOutMsg = "start "; // User input of "newgame".
const char* const computerOutMsg = "computer"; // Versus computer.
const char* const eitherOutMsg = "either"; // Either colour.
const char* const boardOutMsg = "board"; // User input of "print".
const char* const hintBestOutMsg = "hint best"; // User input of "hint".
const char* const hintAllOutMsg = "hint all"; // User input of "possible".
const char* const resignOutMsg = "resign"; // User input of "resign".
const char* const columnLetters = "abcdefgh"; // Chess board column letters.
const char* const rowNumbers = "12345678"; // Chess board row numbers.
const char* const promotables = "qrbn"; // Queen, Rook, Bishop, Knight.

// Expected messages from the server.
const char* const startedInMsg = "started "; // Game started.
const int lenStartedInMsg = 8;
const char* const okInMsg = "ok"; // Valid move given by player.
const char* const movedInMsg = "moved "; // Move made by opponent.
const int lenMovedInMsg = 6;
const char* const startboardInMsg = "startboard"; // Start of board response.
const char* const endboardInMsg = "endboard"; // End of board response.

// Other global constants.
const char* const space = " ";
const int strMatch = 0;
const int maxBufferSize = 80;
const int evenFactor = 2;
const char* const readMode = "r";
const char* const writeMode = "w";

// Contains information for valid command line arguments.
typedef struct CommandArgs {
    char* port; // The localhost port the server is listening on.
    bool versusGiven; // True if the --versus argument was given.
    bool versusMachine; // True when the player is to play against a machine.
    bool versusHuman; // True when the player is to play against a human.
    bool colourGiven; // True if the --col argument was given.
    bool isWhite; // True if the player colour is white.
    bool isBlack; // True if the player colour is black.
} CommandArgs;

// Contains information pertaining to the game state.
typedef struct GameState {
    bool isStarted; // Has the game been started?
    bool isFinished; // Is the game finished?
    bool isPlayerTurn; // Is it the player's turn?
} GameState;

// Contains information that each thread needs to access.
typedef struct ThreadArgs {
    struct GameState statusGame;
    struct CommandArgs cmdArgs;
    int fdSocket;
    // REF: Learned about a pthread_mutex and associated functions here:
    // REF: https://man7.org/linux/man-pages/man3/pthread_mutex_lock.3p.html
    // REF: https://www.geeksforgeeks.org
    // REF: /mutex-lock-for-linux-thread-synchronization/
    pthread_mutex_t lock;
} ThreadArgs;

// Exit functions.
/* exit_server_closed()
 * --------------------
 * Closes the socket file stream, prints the error message for a closed server
 * and exits with status 3.
 *
 * fpSocket: A file stream to the socket that is connected to
 *           the port specified in the command line arguments.
 */
void exit_server_closed(FILE* fpSocket)
{
    fclose(fpSocket);
    fprintf(stderr, serverClosedError);
    exit(statusServerClosed);
}

/* exit_invalid_cmd_arg()
 * ----------------------
 * Prints the error message for an invalid command line argument to standard
 * error and exits the program with status 5.
 *
 * cmdArgs: A pointer to a struct containing information pertaining
 *          to the command line arguments given.
 */
void exit_invalid_cmd_arg(void)
{
    fprintf(stderr, invalidCmdArgsError);
    exit(statusInvalidCmdArgs);
}

/* exit_port_check_fail()
 * ----------------------
 * Prints the error message when uqchess client is unable to create a socket
 * and connect to the server on the specified port of localhost. Exits with
 * status 18.
 *
 * cmdArgs: A pointer to a struct containing information pertaining
 *          to the command line arguments given.
 */
void exit_port_check_fail(CommandArgs cmdArgs)
{
    fprintf(stderr, portCheckError, cmdArgs.port);
    exit(statusPortCheckFail);
}

/* check_has_following_arg()
 * ------------------------------
 * Checks if the command line argument being checked has an argument after it.
 * Does nothing if the condition is true, exits otherwise.
 *
 * currentArgIndex: The index of the current command line argument being
 *                  checked.
 * argc: The size of argv[], including the program name.
 */
void check_has_following_arg(int currentArgIndex, int argc)
{
    if (currentArgIndex >= argc) {
        // There is no following argument.
        exit_invalid_cmd_arg();
    }
}

/* check_optional_args()
 * ---------------------
 * Checks if the optional arguments --versus or --out are given, and that
 * they are followed by a valid option value. Updates the CommandArgs struct
 * if valid, exits otherwise.
 *
 * cmdArgs: A pointer to a struct containing information pertaining to the
 *          command line arguments given.
 * argc: The size of argv[], including the program name.
 * argv: The array of command line arguments given.
 * argNum: A pointer to the index of the current argument being checked.
 *
 */
void check_optional_args(
        CommandArgs* cmdArgs, int argc, char** argv, int* argNum)
{
    int currentArgIndex = *argNum;
    char* arg = argv[currentArgIndex];
    if (strcmp(arg, colourArg) == strMatch) { // --col argument given.
        if (cmdArgs->colourGiven) { // --col argument was given twice.
            exit_invalid_cmd_arg();
        }
        cmdArgs->colourGiven = true;
        currentArgIndex++; // Look at the next arg.
        check_has_following_arg(currentArgIndex, argc); // Is there a next arg?

        arg = argv[currentArgIndex];
        if (!((strcmp(arg, blackArg) == strMatch)
                    || (strcmp(arg, whiteArg) == strMatch))) {
            // The next argument is neither of "black" or "white".
            exit_invalid_cmd_arg();
        } else if (strcmp(arg, whiteArg) == strMatch) { // "white" was given.
            cmdArgs->isWhite = true;
        } else if (strcmp(arg, blackArg) == strMatch) { // "black" was given.
            cmdArgs->isBlack = true;
        }
    } else if (strcmp(arg, versusArg) == strMatch) { // --versus argument given.
        if (cmdArgs->versusGiven) { // --versus argument was given twice.
            exit_invalid_cmd_arg();
        }
        cmdArgs->versusGiven = true;
        currentArgIndex++; // Look at the next arg.
        check_has_following_arg(currentArgIndex, argc); // Is there a next arg?

        arg = argv[currentArgIndex];
        if (!((strcmp(arg, machineArg) == strMatch)
                    || (strcmp(arg, humanArg) == strMatch))) {
            // The next argument is neither of "machine" or "human".
            exit_invalid_cmd_arg();
        } else if (strcmp(arg, machineArg) == strMatch) {
            // "machine" was given.
            cmdArgs->versusMachine = true;
        } else if (strcmp(arg, humanArg) == strMatch) { // "human" was given.
            cmdArgs->versusHuman = true;
        }
    } else {
        exit_invalid_cmd_arg(); // Argument is neither --versus or --col.
    }

    // Update value of pointer so that handle_cmd_args() can look at the next
    // arg in the loop.
    *argNum = currentArgIndex;
}

/* handle_cmd_args()
 * -----------------
 * Checks that the provided command line arguments are valid. Updates the
 * cmdArgs struct pointer if valid, exits otherwise.
 *
 * cmdArgs: A pointer to a struct containing information pertaining to the
 *          command line arguments given.
 * argc: The size of argv[], including the program name.
 * argv: The array of command line arguments given.
 */
void handle_cmd_args(CommandArgs* cmdArgs, int argc, char** argv)
{
    // Check if the minimum number of command line arguments are given.
    if (argc < minReqCmdArgs) {
        exit_invalid_cmd_arg();
    }

    // Check if the user gave too many command line arguments.
    if (argc > maxPossibleCmdArgs) {
        exit_invalid_cmd_arg();
    }

    // Check each argument after the program name.
    for (int i = firstCmdArgIndex; i < argc; i++) {
        char* arg = argv[i];
        if (strlen(arg) == 0) { // User gave "" as an argument.
            exit_invalid_cmd_arg();
        }

        // Check if port argument was supplied.
        if (i == firstCmdArgIndex) {
            if ((strcmp(arg, versusArg) == strMatch)
                    || (strcmp(arg, colourArg) == strMatch)) {
                // The port must be given before the optional arguments.
                exit_invalid_cmd_arg();
            } else {
                // Given that the argument isn't --versus or --col, assume
                // that it is a port.
                cmdArgs->port = arg;
            }
        }

        // Handle the optional arguments.
        if ((i == firstOptionalIndex) || (i == secondOptionalIndex)) {
            check_optional_args(cmdArgs, argc, argv, &i);
        }
    }

    // Check if --versus arg was given, if not, assign default (machine).
    if (!cmdArgs->versusGiven) {
        cmdArgs->versusMachine = true;
    }

    // Check if --col arg was given when playing against a machine,
    // if not, assign default (white).
    if (!cmdArgs->colourGiven && cmdArgs->versusMachine) {
        cmdArgs->isWhite = true;
    }
}

/* check_client_port()
 * -------------------
 * Attempts to create a socket and connect the socket to the port
 * specified by the user in the command line argument. Exits if unable
 * to create the socket of connect to the port.
 *
 * cmdArgs: A pointer to a struct containing information pertaining
 *          to the command line arguments given.
 *
 * Returns: A file descriptor of the created socket.
 */
int check_client_port(CommandArgs cmdArgs)
{
    // Create initial address info struct and clear it. Set relevant protocols.
    struct addrinfo* ai = 0;
    struct addrinfo hints;
    memset(&hints, 0, sizeof(struct addrinfo));
    hints.ai_family = AF_INET; // Use IPv4 protocol.
    hints.ai_socktype = SOCK_STREAM; // Reliable byte stream connection.
    int err;

    // Update addrinfo struct for given port.
    if ((err = getaddrinfo(localhost, cmdArgs.port, &hints, &ai))) {
        // Updating addrinfo struct failed.
        freeaddrinfo(ai);
        exit_port_check_fail(cmdArgs);
    }

    // Create socket file descriptor.
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        // Creating the socket file descriptor failed.
        freeaddrinfo(ai);
        exit(statusUnexpectedSysCall);
    }

    // Connect the socket.
    if (connect(fd, ai->ai_addr, sizeof(struct sockaddr))) {
        // Connection failed.
        freeaddrinfo(ai);
        exit_port_check_fail(cmdArgs);
    }

    freeaddrinfo(ai);
    return fd; // Return the file descriptor of the socket.
}

/* send_to_server()
 * ----------------
 * Sends the given message to the server at the port address specified in the
 * command line arguments.
 *
 * fdSocket: A file descriptor to the socket that is connected to the port
 *           specified in the command line arguments.
 * message: The message to send to the server.
 */
void send_to_server(int fdSocket, char* message)
{
    // REF: Learned how to close a file pointer but retain the use of a file
    // REF: descriptor at:
    // REF: https://stackoverflow.com/questions/1603916/close-a-
    // REF: file-pointer-without-closing-the-underlying-file-descriptor
    int fdSocketCopy = dup(fdSocket);
    FILE* fpSocket = fdopen(fdSocketCopy, writeMode);
    if (fpSocket == NULL) {
        exit(statusUnexpectedSysCall); // File stream didn't open correctly.
    }

    // Send message to the server, flush the stream and close it.
    fprintf(fpSocket, "%s\n", message);
    fflush(fpSocket);
    fclose(fpSocket);
}

/* handle_newgame_command()
 * ------------------------
 * Prepares a "start" message to send to the server whenever the "newgame"
 * command is entered into stdin.
 *
 * threadInfo: A struct containing information for a thread.
 *             Contains the command line arguments given, the game state,
 *             the file descriptor of the socket to the connected port
 *             and a lock.
 */
void handle_newgame_command(ThreadArgs threadInfo)
{
    char message[maxBufferSize]; // Valid messages won't exceed 80 chars.
    strcpy(message, startOutMsg); // Append "start " to the message.

    if (threadInfo.cmdArgs.versusMachine) {
        // Append "computer " to the message.
        strcat(message, computerOutMsg);
        strcat(message, space);
    } else if (threadInfo.cmdArgs.versusHuman) {
        // Append "human " to the message.
        strcat(message, humanArg);
        strcat(message, space);
    }

    if (threadInfo.cmdArgs.isWhite) {
        // Append "white" to the message.
        strcat(message, whiteArg);
    } else if (threadInfo.cmdArgs.isBlack) {
        // Append "black" to the message.
        strcat(message, blackArg);
    } else {
        // Append "either" to the message.
        strcat(message, eitherOutMsg);
    }

    send_to_server(threadInfo.fdSocket, message);
}

/* handle_print_command()
 * ----------------------
 * Handles the case when "print" or "resign" has been entered into stdin.
 * Prints an error if the game hasn't been started,
 * sends the appropriate message to the server otherwise.
 *
 * threadInfo: A struct containing information for a thread.
 *             Contains the command line arguments given, the game state,
 *             the file descriptor of the socket to the connected port
 *             and a lock.
 * message: A global constant string e.g "board" to send to the server.
 */
void handle_print_or_resign_command(
        ThreadArgs threadInfo, const char* const message)
{
    // Check if the game has been started, if not, print error and return.
    if (!threadInfo.statusGame.isStarted) {
        fprintf(stderr, notInProgressError);
    } else {
        // REF: Learned how to cast a const char* const to a char* here:
        // REF: https://stackoverflow.com/questions/25549562/
        // REF: how-to-convert-const-char-to-char-in-c
        send_to_server(threadInfo.fdSocket, (char*)message);
    }
}

/* handle_hint_or_possible_command()
 * ---------------------------------
 * Sends the specified message to the server if the game is in progress and
 * it is the user's turn, prints the respective error otherwise.
 *
 * threadInfo: A struct containing information for a thread.
 *             Contains the command line arguments given, the game state,
 *             the file descriptor of the socket to the connected port
 *             and a lock.
 * message: A global constant string e.g "hint best" to send to the server.
 */
void handle_hint_or_possible_command(
        ThreadArgs threadInfo, const char* const message)
{
    // Check if the game has started if not, inform the player.
    if (!threadInfo.statusGame.isStarted) {
        fprintf(stderr, notInProgressError);
    } else if (!threadInfo.statusGame.isPlayerTurn) { // Check player turn.
        // Not the player's turn, let them know.
        fprintf(stderr, notYourTurnError);
    } else {
        // The game has started and it is the player's turn.
        send_to_server(threadInfo.fdSocket, (char*)message);
    }
}

/* is_valid_promotion()
 * --------------------
 * Checks if the given character is a promotion character "qrbn", representing
 * Queen, Rook, Bishop, Knight.
 *
 * promotion: The character (usually taken from a move command) to be checked.
 */
bool is_valid_promotion(char promotion)
{
    for (int i = 0; i < (int)strlen(promotables); i++) {
        if (promotion == promotables[i]) {
            return true; // Match detected.
        }
    }

    return false; // No match detected.
}

/* is_valid_row()
 * --------------
 * Checks if the given character is a row character in the range 1 to 8.
 *
 * row: The character (usually taken from a move command) to be checked.
 */
bool is_valid_row(char row)
{
    for (int i = 0; i < (int)strlen(rowNumbers); i++) {
        if (row == rowNumbers[i]) {
            return true; // Match detected.
        }
    }

    return false; // No match detected.
}

/* is_valid_column()
 * -----------------
 * Checks if the given character is a column character in between a to h.
 *
 * column: The character (usually taken from a move command) to be checked.
 */
bool is_valid_column(char column)
{
    for (int i = 0; i < (int)strlen(columnLetters); i++) {
        if (column == columnLetters[i]) {
            return true; // Match detected.
        }
    }

    return false; // No match detected.
}

/* handle_move_command()
 * ---------------------
 * Checks if a move command is valid. Sends the corresponding to the server,
 * prints the appropriate error message otherwise.
 *
 * threadInfo: A struct containing information for a thread.
 *             Contains the command line arguments given, the game state,
 *             the file descriptor of the socket to the connected port
 *             and a lock.
 * userInput: User input from stdin.
 */
void handle_move_command(ThreadArgs threadInfo, char* userInput)
{
    // "move " has already been checked to be at the start of the user input.
    userInput += strlen(moveInput); // Move array pointer along.

    // Check if the remaining part of the user input is 4 or 5 chars long.
    int lenMoveCoord = strlen(userInput);
    if ((lenMoveCoord != minLenMoveCoord)
            && (lenMoveCoord != maxLenMoveCoord)) {
        fprintf(stderr, invalidCommandError);
        return;
    }

    // Check the validity of the first four characters in the move command.
    for (int i = 0; i < minLenMoveCoord; i++) {
        // If i is odd, check if it is a column in the range "abcdefgh".
        if (i % evenFactor == 0) { // i is even.
            if (!is_valid_column(*userInput)) {
                fprintf(stderr, invalidCommandError);
                return;
            }
        } else { // i is even, check if it is a row in "12345678".
            if (!is_valid_row(*userInput)) {
                fprintf(stderr, invalidCommandError);
                return;
            }
        }
        userInput++; // Move the array pointer along by 1.
    }

    // If a promotion was part of the move command, check if it is promotable.
    if (lenMoveCoord == maxLenMoveCoord) {
        if (!is_valid_promotion(*userInput)) {
            fprintf(stderr, invalidCommandError);
            return;
        }
        userInput++; // Move the string pointer along by 1.
    }

    // Check if it is the player's turn.
    if (!threadInfo.statusGame.isPlayerTurn) {
        fprintf(stderr, notYourTurnError);
        return;
    }

    // Move array pointer back to the start of the string.
    userInput -= (strlen(moveInput) + lenMoveCoord);
    // This is a valid message, send it to the server.
    send_to_server(threadInfo.fdSocket, userInput);
}

/* handle_user_input()
 * -------------------
 * A start routine for userInputThread. Reads user input from stdin.
 * Checks if the input is a valid command.
 * Prints an error message if an invalid command is given.
 *
 * arg: Contains a ThreadArgs struct pointer. ThreadArgs is a struct containing
 *      the command line arguments given, the game state, the file descriptor
 *      of the socket to the connected port and a lock.
 */
void* handle_user_input(void* arg)
{
    ThreadArgs* threadInfo = (ThreadArgs*)arg;

    // Repeatedly accept user input until EOF.
    while (true) {
        char* userInput = read_line(stdin);
        if (userInput == NULL) {
            // Quit command?
            exit(statusSuccess);
        }

        if (strcmp(userInput, newgameInput) == strMatch) {
            // A user input of "newgame".
            handle_newgame_command(*threadInfo);
        } else if (strcmp(userInput, printInput) == strMatch) {
            // A user input of "print".
            handle_print_or_resign_command(*threadInfo, boardOutMsg);
        } else if (strcmp(userInput, hintInput) == strMatch) {
            // A user input of "hint".
            handle_hint_or_possible_command(*threadInfo, hintBestOutMsg);
        } else if (strcmp(userInput, possibleInput) == strMatch) {
            // A user input of "possible".
            handle_hint_or_possible_command(*threadInfo, hintAllOutMsg);
        } else if (strncmp(userInput, moveInput, lenMoveInput) == strMatch) {
            // User input starts with "move ".
            handle_move_command(*threadInfo, userInput);
        } else if (strcmp(userInput, resignInput) == strMatch) {
            // User input of "resign".
            handle_print_or_resign_command(*threadInfo, resignOutMsg);
        } else if (strcmp(userInput, quitInput) == strMatch) {
            // User input of "quit".
            free(userInput); // Free all heap memory before exiting.
            exit(statusSuccess);
        } else {
            // Invalid user input, does not match one of the above.
            fprintf(stderr, invalidCommandError);
        }

        free(userInput);
    }

    return NULL;
}

/* start_game()
 * ------------
 * Updates the game state to show that a game is in progress.
 *
 * threadInfo: A struct containing information for a thread.
 *             Contains the command line arguments given, the game state,
 *             the file descriptor of the socket to the connected port
 *             and a lock.
 */
void start_game(ThreadArgs* threadInfo)
{
    // Learned how to lock and unlock a mutex at the link below:
    // REF: https://www.geeksforgeeks.org
    // REF: /mutex-lock-for-linux-thread-synchronization/
    pthread_mutex_lock(&threadInfo->lock);
    threadInfo->statusGame.isStarted = true;
    pthread_mutex_unlock(&threadInfo->lock);
}

/* player_turn_on()
 * ----------------
 * Updates the game state to show that it is the player's turn.
 *
 * threadInfo: A struct containing information for a thread.
 *             Contains the command line arguments given, the game state,
 *             the file descriptor of the socket to the connected port
 *             and a lock.
 */
void player_turn_on(ThreadArgs* threadInfo)
{
    pthread_mutex_lock(&threadInfo->lock);
    threadInfo->statusGame.isPlayerTurn = true;
    pthread_mutex_unlock(&threadInfo->lock);
}

/* player_turn_off()
 * -----------------
 * Updates the game state to show that it is NOT the player's turn.
 *
 * threadInfo: A struct containing information for a thread.
 *             Contains the command line arguments given, the game state,
 *             the file descriptor of the socket to the connected port
 *             and a lock.
 */
void player_turn_off(ThreadArgs* threadInfo)
{
    pthread_mutex_lock(&threadInfo->lock);
    threadInfo->statusGame.isPlayerTurn = false;
    pthread_mutex_unlock(&threadInfo->lock);
}

/* handle_started_msg()
 * --------------------
 * Updates the player turn and the game started status when a "started black"
 * or "started white" message is received from the server.
 *
 * threadInfo: A struct containing information for a thread.
 *             Contains the command line arguments given, the game state,
 * response: The message received from the server. This is assumed to conform
 *           to the specified protocol.
 */
void handle_started_msg(ThreadArgs* threadInfo, char* response)
{
    response += lenStartedInMsg; // Move array pointer along.
    // It is assumed that the server only sends correct messages e.g. "black"
    // or "white".
    pthread_mutex_lock(&threadInfo->lock);
    if (strcmp(response, blackArg) == strMatch) {
        threadInfo->statusGame.isPlayerTurn = false;
    } else if (strcmp(response, whiteArg) == strMatch) {
        threadInfo->statusGame.isPlayerTurn = true; // White plays first.
    } // Anything else is an invalid message, but this error is not reported.

    pthread_mutex_unlock(&threadInfo->lock);
    start_game(threadInfo);
}

/* handle_server()
 * ---------------
 * The start routing for serverThread. Reads messages returned from the
 * server and prints the required subset to stout and update the game state
 * as applicable.
 *
 * arg: Contains a ThreadArgs struct pointer. ThreadArgs is a struct containing
 *      the command line arguments given, the game state, the file descriptor
 *      of the socket to the connected port and a lock.
 */
void* handle_server(void* arg)
{
    ThreadArgs* threadInfo = (ThreadArgs*)arg;
    FILE* fpSocket = fdopen(threadInfo->fdSocket, readMode);

    // Keep listening to the server until it disconnects.
    while (true) {
        char* response = read_line(fpSocket);
        if (response == NULL) { // Disconnection from server.
            exit_server_closed(fpSocket);
        }

        if ((strcmp(response, startboardInMsg) == strMatch)
                || ((strcmp(response, endboardInMsg) == strMatch))) {
            continue; // "startboard" and "endboard" are ignored.
        }
        printf("%s\n", response);
        fflush(stdout);
        if (strncmp(response, startedInMsg, lenStartedInMsg) == strMatch) {
            // "started" message received from server. Update game state.
            handle_started_msg(threadInfo, response);
        } else if (strcmp(response, okInMsg) == strMatch) {
            // "ok" message received from server. Update game state.
            player_turn_off(threadInfo);
        } else if (strncmp(response, movedInMsg, lenMovedInMsg) == strMatch) {
            // "moved " message received from server. Update game state.
            player_turn_on(threadInfo);
        }
        free(response);
    }

    fclose(fpSocket);
    return NULL;
}

/* build_thread_data()
 * -------------------
 * Initialises a ThreadArgs struct.
 *
 * Returns: A struct containing information for a thread.
 *          Contains the command line arguments given, the game state,
 *          the file descriptor of the socket to the connected port
 *          and a lock.
 */
void build_thread_data(ThreadArgs* threadInfo, GameState gameInfo,
        CommandArgs cmdArgs, int fdSocket)
{
    threadInfo->statusGame = gameInfo;
    threadInfo->cmdArgs = cmdArgs;
    threadInfo->fdSocket = fdSocket;
    // Learned how to initialise a mutex at the link below:
    // REF: https://www.geeksforgeeks.org
    // REF: /mutex-lock-for-linux-thread-synchronization/
    pthread_mutex_init(&threadInfo->lock, NULL);
}

/* main()
 * ------
 * Executes the uqchessclient program.
 *
 * argc: The count of command line arguments.
 * argv: An array of command line arguments given.
 */
int main(int argc, char** argv)
{
    // Check the command line arguments, save to a struct if valid.
    // REF: Learned about initialising a struct to zero.
    // REF: https://stackoverflow.com/questions/1998752
    // REF: /memset-or-value-initialization-to-zero-out-a-struct
    struct CommandArgs cmdArgs = {0};
    handle_cmd_args(&cmdArgs, argc, argv);

    // Create a socket and connect to the server on the specified port.
    int fdSocket = check_client_port(cmdArgs);
    struct GameState gameInfo = {0};

    // Print welcome message. Flush stdout.
    printf(welcomeMessage);
    fflush(stdout);

    // Initialise ThreadArgs struct, so both threads can access this data.
    struct ThreadArgs threadInfo = {0};
    build_thread_data(&threadInfo, gameInfo, cmdArgs, fdSocket);
    // Send a "start" message to the server with the appropriate arguments.
    handle_newgame_command(threadInfo);

    // Create thread used to handle user input.
    pthread_t userInputThread;
    pthread_create(&userInputThread, NULL, handle_user_input, &threadInfo);
    // Create thread used to handle messages from the server.
    pthread_t serverThread;
    pthread_create(&serverThread, NULL, handle_server, &threadInfo);
    pthread_join(userInputThread, NULL);
    pthread_join(serverThread, NULL);

    close(fdSocket);
    exit(statusSuccess);
}
