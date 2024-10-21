#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <ctype.h>
#include <netdb.h>
#include <unistd.h>
#include <pthread.h>

// Exit codes.
const int statusSuccess = 0;
const int statusPortCheckFail = 8;
const int statusInvalidCmdArgs = 16;

// stdout messages.

// stderr messages.
const char* const portCheckError
        = "uqchessserver: unable to listen on port \"%s\"\n";
const char* const invalidCmdArgsError
        = "./uqchessserver [--listenOn portnumber] [--max num]\n";

// Command line arguments.
const char* const listenOnArg = "--listenOn";
const char* const maxClientsArg = "--max";

// Command line argument handling constants.
const int limitMaxClients = 500; // Max simultaneous client connections.
const int maxPossibleCmdArgs = 5;
const int firstCmdArgIndex = 1;
const char* const plusSign = "+";
const int numPrefixPortNumArg = 1;
const char* const portZero = "0";
const int numCharsPortZero = 2;

// Other global constants.
const int strMatch = 0;
const int maxBufferSize = 80;

// Contains information for valid command line arguments.
typedef struct CommandArgs {
    bool listenOnGiven;
    char* port; // The localhost port the server is listening on.
    // The number of simultaneous client connections to be permitted.
    bool maxClientsGiven;
    int maxClients;
} CommandArgs;

// Exit functions.

/* exit_port_check_fail()
 * ----------------------
 * Prints the error message when uqchessserver is unable to listen on
 * the given port. Exits with status 8.
 *
 */
void exit_port_check_fail(CommandArgs cmdArgs)
{
    fprintf(stderr, portCheckError, cmdArgs.port);
    exit(statusPortCheckFail);
}

/* exit_invalid_cmd_args()
 * -----------------------
 * Prints the error message for an invalid command line to standard error and
 * exits the program with status 16.
 */
void exit_invalid_cmd_args(void)
{
    fprintf(stderr, invalidCmdArgsError);
    exit(statusInvalidCmdArgs);
}

/* check_is_empty_string()
 * -----------------------
 * A helper function for handling command line arguments. Checks if the given
 * string is the empty string, exits if true, does nothing otherwise.
 *
 * arg: A command line argument.
 */
void check_is_empty_string(char* arg)
{
    if (strlen(arg) == 0) { // User gave "" as an argument.
        exit_invalid_cmd_args();
    }
}

/* check_has_following_arg()
 * -------------------------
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
        exit_invalid_cmd_args();
    }
}

/* check_listenon_args()
 * ---------------------
 * Checks that the --listenOn argument is not given twice and that is is
 * followed by another argument. Update the CommandArgs struct if valid, exits
 * otherwise.
 *
 * cmdArgs: A pointer to a struct containing information pertaining to the
 *          command line arguments given.
 * currentArgIndex: The index of the current command line argument being
 *                  checked.
 * argc: The size of argv[], including the program name.
 * argv: The array of command line arguments given.
 */
void check_listenon_args(
        CommandArgs* cmdArgs, int* currentArgIndex, int argc, char** argv)
{
    int argNum = *currentArgIndex;
    // REF: Learned about one line if statements here:
    // REF: https://stackoverflow.com/questions/44988201/
    // REF: do-nothing-in-the-else-part-of-the-ternary-operator
    // "--listenOn" was already given
    if (cmdArgs->listenOnGiven) {
        exit_invalid_cmd_args();
    }
    cmdArgs->listenOnGiven = true;
    argNum++;
    check_has_following_arg(argNum, argc);
    char* arg = argv[argNum];
    check_is_empty_string(arg); // Was "" given as the argument?

    *currentArgIndex = argNum; // Update value so that next arg is checked.
    cmdArgs->port = arg;
}

/* check_max_clients_args()
 * ------------------------
 * Checks that the --max argument is not given twice and that it is followed
 * by non-negative integer less than or equal to 500. Updates the CommandArgs
 * struct if valid, exits otherwise.
 *
 * cmdArgs: A pointer to a struct containing information pertaining to the
 *          command line arguments given.
 * currentArgIndex: The index of the current command line argument being
 *                  checked.
 * argc: The size of argv[], including the program name.
 * argv: The array of command line arguments given.
 *
 */
void check_max_clients_args(
        CommandArgs* cmdArgs, int* currentArgIndex, int argc, char** argv)
{
    int argNum = *currentArgIndex;

    // "--max" was already given.
    if (cmdArgs->maxClientsGiven) {
        exit_invalid_cmd_args();
    }
    cmdArgs->maxClientsGiven = true;
    argNum++;
    check_has_following_arg(argNum, argc);
    char* arg = argv[argNum];
    check_is_empty_string(arg); // Was "" given as the argument?

    int maxClientsSpecified = atoi(arg); // An arg of "blah" returns 0.
    if ((maxClientsSpecified <= 0) || (maxClientsSpecified > limitMaxClients)) {
        // The maximum number of ports is not a non-negative integer below 500.
        exit_invalid_cmd_args();
    }

    *currentArgIndex = argNum;
    cmdArgs->maxClients = maxClientsSpecified;
}

/* handle_cmd_args()
 * -----------------
 * Checks that the provided command line arguments are valid. Updates the
 * CommandArgs struct if valid, exits otherwise.
 *
 * cmdArgs: A pointer to a struct containing information pertaining to the
 *          command line arguments given.
 * argc: The size of argv[], including the program name.
 * argv: The array of command line arguments given.
 */
void handle_cmd_args(CommandArgs* cmdArgs, int argc, char** argv)
{
    if (argc > maxPossibleCmdArgs) {
        exit_invalid_cmd_args();
    }

    for (int i = firstCmdArgIndex; i < argc; i++) {
        char* arg = argv[i];
        check_is_empty_string(arg); // Was "" given as an argument?

        // Check optional args.
        if (strcmp(arg, listenOnArg) == strMatch) {
            check_listenon_args(cmdArgs, &i, argc, argv);
        } else if (strcmp(arg, maxClientsArg) == strMatch) {
            check_max_clients_args(cmdArgs, &i, argc, argv);
        } else {
            // Argument is neither --listenOn or --max.
            exit_invalid_cmd_args();
        }
    }
}

/* check_server_port()
 * -------------------
 * Attempts to create a socket and connect the socket to the port specified
 * by the user in the command line arguments. Exits if unable to create the
 * socket or connect to the port.
 *
 * cmdArgs: A struct containing information pertaining to the command line
 *          arguments given.
 *
 * Returns: A file descriptor of the created socket.
 */
int check_server_port(CommandArgs cmdArgs)
{
    char* listenToPort = (char*)portZero;
    // Check if port is zero or absent. If absent, assign ephemeral port.
    if (cmdArgs.listenOnGiven) {
        listenToPort = cmdArgs.port;
    }

    struct addrinfo* ai = 0;
    struct addrinfo hints;
    memset(&hints, 0, sizeof(struct addrinfo));
    hints.ai_family = AF_INET; // IPv4
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;
    int err;

    if ((err = getaddrinfo(NULL, listenToPort, &hints, &ai))) {
        freeaddrinfo(ai);
        exit_port_check_fail(cmdArgs);
    }

    // create a socket and bind it to ain address/port
    int serv = socket(AF_INET, SOCK_STREAM, 0); // 0 == default stream protocol
    if (bind(serv, ai->ai_addr, sizeof(struct sockaddr))) {
        freeaddrinfo(ai);
        exit_port_check_fail(cmdArgs);
    }

    struct sockaddr_in ad;
    memset(&ad, 0, sizeof(struct sockaddr_in));
    socklen_t len = sizeof(struct sockaddr_in);
    if (getsockname(serv, (struct sockaddr*)&ad, &len)) {
        freeaddrinfo(ai);
        exit_port_check_fail(cmdArgs);
    }
    // Check if this print statement stays.
    printf("%u\n", ntohs(ad.sin_port));

    int fdConnect = accept(serv, 0, 0);
    freeaddrinfo(ai);
    return fdConnect;
}

/* main()
 * ------
 * Executes the uqchessserver program.
 *
 * argc: The count of command line arguments.
 * argv: An array of command line arguments given.
 */
int main(int argc, char** argv)
{
    // Check the command line arguments, save to a struct if valid.
    struct CommandArgs cmdArgs = {0};
    handle_cmd_args(&cmdArgs, argc, argv);

    // int fdSocket = check_server_port(cmdArgs);
    //  struct EngineData engineInfo = start_stockfish_engine();
    exit(statusSuccess);
}
