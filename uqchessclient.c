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
const int statusInvalidCmdArgs = 5;
const int statusPortCheckFail = 18;
const int statusUnexpectedSysCall = 99;
// stdout messages.
const char* const welcomeMessage
        = "Welcome to UQChessClient - written by REDACTED\n";
// stderror messages.
const char* const invalidCmdArgsError
        = "Usage: uqchessclient port [--versus machine|human]"
          " [--col black|white]\n";
const char* const portCheckError
        = "uqchessclient: can't connect to port \"%s\"\n";
const char* const invalidCommandError = "Try again - command is not valid\n";
const char* const notInProgressError
        = "Invalid command - game is not in progress\n";

// Command line arguments.
const char* const versusArg = "--versus";
const char* const colourArg = "--col";
const char* const whiteArg = "white";
const char* const blackArg = "black";
const char* const machineArg = "machine";
const char* const humanArg = "human";
const char* const dashes = "--";
// Other command line argument handling constants.
const char* const emptyString = "";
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
const char* const moveInput = "move";
const int lenMoveInput = 4;
const char* const resignInput = "resign";
const char* const quitInput = "quit";

// Messages to be sent to the server.
// Check if a trailing newline is required.
const char* const startOutMsg = "start\n"; // User input of "newgame".
const char* const boardOutMsg = "board\n"; // User input of "print".
const char* const hintBestOutMsg = "hint best\n"; // User input of "hint".
const char* const hintAllOutMsg = "hint all\n"; // User input of "possible".
const char* const resignOutMsg = "resign\n"; // User input of "resign".
const char* const moveOutMsg = "move\n"; // User input of "move".

// Other global constants.
const int strMatch = 0;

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
    bool isStarted;
    bool isPlayerTurn;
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
        currentArgIndex++;
        check_has_following_arg(currentArgIndex, argc);

        arg = argv[currentArgIndex];
        if (!((strcmp(arg, blackArg) == strMatch)
                    || (strcmp(arg, whiteArg) == strMatch))) {
            // The next argument is neither of "black" or "white".
            exit_invalid_cmd_arg();
        } else if (strcmp(arg, whiteArg) == strMatch) {
            cmdArgs->isWhite = true;
        } else if (strcmp(arg, blackArg) == strMatch) {
            cmdArgs->isBlack = true;
        }
    } else if (strcmp(arg, versusArg) == strMatch) { // --versus argument given.
        if (cmdArgs->versusGiven) { // --versus argument was given twice.
            exit_invalid_cmd_arg();
        }
        cmdArgs->versusGiven = true;
        currentArgIndex++;
        check_has_following_arg(currentArgIndex, argc);

        arg = argv[currentArgIndex];
        if (!((strcmp(arg, machineArg) == strMatch)
                    || (strcmp(arg, humanArg) == strMatch))) {
            // The next argument is neither of "machine" or "human".
            exit_invalid_cmd_arg();
        } else if (strcmp(arg, machineArg) == strMatch) {
            cmdArgs->versusMachine = true;
        } else if (strcmp(arg, humanArg) == strMatch) {
            cmdArgs->versusHuman = true;
        }
    } else {
        exit_invalid_cmd_arg(); // Argument is neither --versus or --col.
    }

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

    for (int i = firstCmdArgIndex; i < argc; i++) {
        char* arg = argv[i];
        if (strlen(arg) == 0) { // User gave "" as an argument.
            exit_invalid_cmd_arg();
        }

        // Check if port argument was supplied.
        if (i == firstCmdArgIndex) {
            if ((strcmp(arg, versusArg) == strMatch)
                    || (strcmp(arg, colourArg) == strMatch)) {
                exit_invalid_cmd_arg();
            } else {
                // Argument must be a port.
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

    // Create socket.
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
 * threadInfo: A struct containing information for a thread.
 *             Contains the command line arguments given, the game state,
 *             the file descriptor of the socket to the connected port
 *             and a lock.
 * message: The message to send to the server.
 */
void send_to_server(ThreadArgs threadInfo, char* message)
{
    // REF: Learned how to close a file pointer but retain the use of a file
    // REF: descriptor at:
    // REF: https://stackoverflow.com/questions/1603916/close-a-
    // REF: file-pointer-without-closing-the-underlying-file-descriptor
    int fdSocketCopy = dup(threadInfo.fdSocket);
    FILE* fpSocket = fdopen(fdSocketCopy, "w");
    if (fpSocket == NULL) {
        exit(statusUnexpectedSysCall);
    }
    fprintf(fpSocket, message);
    fclose(fpSocket);
}

/* copy_send_const_msg()
 * ---------------------
 * Copies the given constant string and then sends the copied string to the
 * server.
 *
 * threadInfo: A struct containing information for a thread.
 *             Contains the command line arguments given, the game state,
 *             the file descriptor of the socket to the connected port
 *             and a lock.
 * outMessage: A global constant string to be sent to the server (e.g. "board",
 *             "newgame", etc.).
 */
void copy_send_const_msg(ThreadArgs threadInfo, const char* const outMessage)
{
    char message[strlen(outMessage) + 1];
    strcpy(message, outMessage);
    send_to_server(threadInfo, message);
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
    threadInfo.statusGame.isStarted = true;
    copy_send_const_msg(threadInfo, startOutMsg);

    /*char message[strlen(startOutMsg) + 1];
    strcpy(message, startOutMsg);
    send_to_server(threadInfo, message);*/
}

/* handle_print_command()
 * ----------------------
 * Handles the case when "print" has been entered into stdin. Prints an error
 * if the game hasn't been started, sends a "board" message to the server
 * otherwise.
 *
 * threadInfo: A struct containing information for a thread.
 *             Contains the command line arguments given, the game state,
 *             the file descriptor of the socket to the connected port
 *             and a lock.
 */
void handle_print_command(ThreadArgs threadInfo)
{
    // Check if the game has been started, if not, print error and return.
    if (!threadInfo.statusGame.isStarted) {
        fprintf(stderr, notInProgressError);
    } else {
        copy_send_const_msg(threadInfo, boardOutMsg);
        /*
        char message[strlen(boardOutMsg) + 1];
        strcpy(message, boardOutMsg);
        send_to_server(threadInfo, message);*/
    }
}

/* handle_user_input()
 * -------------------
 * Reads user input from stdin. Checks if the input is a valid command.
 * Prints an error message if an invalid command is given.
 *
 * fdSocket: A file descriptor to the socket that is connected to
 *           the port specified in the command line arguments.
 */
void handle_user_input(ThreadArgs threadInfo)
{
    while (true) {
        char* userInput = read_line(stdin);
        if (userInput == NULL) {
            // Quit command?
            exit(statusSuccess);
        }

        if (strcmp(userInput, newgameInput) == strMatch) {
            threadInfo.statusGame.isStarted = true;
            handle_newgame_command(threadInfo);
        } else if (strcmp(userInput, printInput) == strMatch) {
            handle_print_command(threadInfo);
        } else if (strcmp(userInput, hintInput) == strMatch) {

        } else if (strcmp(userInput, possibleInput) == strMatch) {

        } else if (strncmp(userInput, moveInput, lenMoveInput) == strMatch) {

        } else if (strcmp(userInput, resignInput) == strMatch) {

        } else if (strcmp(userInput, quitInput) == strMatch) {
            free(userInput); // Free all heap memory before exiting.
            exit(statusSuccess);
        } else {
            fprintf(stderr, invalidCommandError);
        }

        free(userInput);
    }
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
struct ThreadArgs build_thread_data(
        GameState gameInfo, CommandArgs cmdArgs, int fdSocket)
{
    struct ThreadArgs threadInfo = {0};
    threadInfo.statusGame = gameInfo;
    threadInfo.cmdArgs = cmdArgs;
    threadInfo.fdSocket = fdSocket;
    // Learned how to initialise a mutex at the link below:
    // REF: https://www.geeksforgeeks.org
    // REF: /mutex-lock-for-linux-thread-synchronization/
    pthread_mutex_init(&threadInfo.lock, NULL);
    return threadInfo;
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
    struct ThreadArgs threadInfo
            = build_thread_data(gameInfo, cmdArgs, fdSocket);
    // Get user input, check if it is valid.
    handle_user_input(threadInfo);

    close(fdSocket);
    exit(statusSuccess);
}
