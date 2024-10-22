#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <ctype.h>
#include <netdb.h>
#include <unistd.h>
#include <pthread.h>
#include <signal.h>
#include <sys/wait.h>
#include "readline.h"

// Exit codes.
const int statusSuccess = 0;
const int statusEngineStartFail = 6;
const int statusEngineUnexpectedFail = 7;
const int statusPortCheckFail = 8;
const int statusInvalidCmdArgs = 16;
const int statusChildStartFail = 98;
const int unexpectedSysCall = 99;

// stdout messages.

// stderr messages.
const char* const portCheckError
        = "uqchessserver: unable to listen on port \"%s\"\n";
const char* const invalidCmdArgsError
        = "./uqchessserver [--listenOn portnumber] [--max num]\n";
const char* const engineStartError
        = "uqchessserver: unable to start communication with chess engine\n";
const char* const engineUnexpectedFailError
        = "uqchessserver: chess engine exited unexpectedly\n";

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

// Server port checking constants.
const int limitConnectionRequests = 10;

// Game engine setup constants.
const int pipeFail = -1;
const int forkFail = -1;
const int dup2Fail = -1;
const int readEnd = 0;
const int writeEnd = 1;
const char* const msgIsReady = "isready\n";
const int lenMsgIsReady = 8;
const char* const msgReadyOk = "readyok";
const char* const msgUci = "uci\n";
const int lenMsgUci = 4;
const char* const msgUciOk = "uciok";
const char* const stockfish = "stockfish";

// Other global constants.
const int strMatch = 0;
const int maxBufferSize = 80;
const char* const readMode = "r";

// Contains information for valid command line arguments.
typedef struct CommandArgs {
    bool listenOnGiven;
    char* port; // The localhost port the server is listening on.
    // The number of simultaneous client connections to be permitted.
    bool maxClientsGiven;
    int maxClients;
} CommandArgs;

typedef struct EngineData {
    int fdPipeOut[2];
    int fdPipeIn[2];
    pid_t childProc;
} EngineData;

// Exit functions.

/* exit_engine_start_fail()
 * ------------------------
 * Prints the error message when Stockfish cannot be started, or an error
 * is detected when writing to Stockfish during starting or when an error is
 * detected when reading responses from Stockfish during starting.
 * Exits with status 6.
 */
void exit_engine_start_fail(void)
{
    fprintf(stderr, engineStartError);
    exit(statusEngineStartFail);
}

/* unexpected_engine_fail()
 * -----------------------------
 * Prints the error message when Stockfish has been started and an error is
 * detected when writing to Stockfish or when Stockfish has been started and
 * EOF is detected.
 * Exits with status
 */
void exit_unexpected_engine_fail(void)
{
    fprintf(stderr, engineUnexpectedFailError);
    exit(statusEngineUnexpectedFail);
}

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

    // create a socket and bind it to an address/port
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

    freeaddrinfo(ai);
    if (listen(serv, limitConnectionRequests) < 0) {
        // Up to 10 connection requests can queue
        // (Reality on moss is that this queue length parameter is ignored).
        freeaddrinfo(ai);
        exit_port_check_fail(cmdArgs);
    }
    return serv;
}

/* engine_start_fail_tasks()
 * -------------------------
 * Kills the child process, reaps it and calls the exit function for the case
 * when uqchessserver is unable to start Stockfish or an error is detected
 * when writing to Stockfish during its initialisation.
 *
 * procId: The process id of the child process (which is running Stockfish).
 */
void engine_start_fail_tasks(pid_t procId)
{
    kill(procId, SIGKILL);
    wait(NULL);
    exit_engine_start_fail();
}

/* start_stockfish_child_tasks()
 * -----------------------------
 * Tasks that the child process created in start_stockfish_engine() needs to
 * undertake. Redirects and closes file descriptors in the child process as
 * appropriate and runs the Stockfish program. Exits with status 98 if the
 * call to execute the Stockfish program fails.
 *
 * engineInfo: A pointer to a struct containing information about the Stockfish
 *             engine that this program makes use of.
 */
void start_stockfish_child_tasks(EngineData* engineInfo)
{
    // Set up the pipe from parent to child.
    close(engineInfo->fdPipeOut[writeEnd]);
    if (dup2(engineInfo->fdPipeOut[readEnd], STDIN_FILENO) == dup2Fail) {
        close(engineInfo->fdPipeOut[readEnd]);
        exit(unexpectedSysCall);
    }
    close(engineInfo->fdPipeOut[readEnd]); // Unused.

    // Set up the pipe from child to parent.
    close(engineInfo->fdPipeIn[readEnd]);
    if (dup2(engineInfo->fdPipeIn[writeEnd], STDOUT_FILENO) == dup2Fail) {
        close(engineInfo->fdPipeIn[writeEnd]);
        exit(unexpectedSysCall);
    }
    close(engineInfo->fdPipeIn[writeEnd]); // Unused.

    // Execute the Stockfish program.
    execlp(stockfish, stockfish, NULL);
    exit(statusChildStartFail); // Child process didn't start properly.
}

/* start_stockfish_parent_tasks()
 * ------------------------------
 * Saves the process id of the child process containing the stockfish program
 * to the EngineData struct, closes unnecessary file descriptors and
 * initialises Stockfish with "isready" and "uci" messages, checking
 * for responses to these messages.
 * Exits if an unexpected system call occurs or if unable to start
 * communication with the Stockfish Engine.
 *
 * engineInfo: A pointer to a struct containing information about the Stockfish
 *             engine that this program makes use of.
 * procId: The process id of the child process (which is running Stockfish).
 */
void start_stockfish_parent_tasks(EngineData* engineInfo, pid_t procId)
{
    engineInfo->childProc = procId;
    // Close unnecessary file descriptors.
    close(engineInfo->fdPipeOut[readEnd]);
    close(engineInfo->fdPipeIn[writeEnd]);

    // Write "isready" to Stockfish.
    if (write(engineInfo->fdPipeOut[writeEnd], msgIsReady, lenMsgIsReady)
            != lenMsgIsReady) {
        // Error encountered when writing "isready" to Stockfish.
        engine_start_fail_tasks(procId);
    }
    // Keep reading until EOF or "readyok" is received.
    FILE* fpParentRead = fdopen(engineInfo->fdPipeIn[readEnd], readMode);
    while (true) {
        char* response = read_line(fpParentRead);
        if (response == NULL) {
            // Stockfish didn't respond with readyok, it must have failed.
            engine_start_fail_tasks(procId);
        }
        if (strcmp(response, msgReadyOk) == strMatch) {
            free(response);
            break; // "readyok" has been recieved.
        }
        free(response);
    }
    // Write "uci" to Stockfish.
    if (write(engineInfo->fdPipeOut[writeEnd], msgUci, lenMsgUci)
            != lenMsgUci) {
        // Error encountered when writing "uci" to Stockfish.
        engine_start_fail_tasks(procId);
    }

    while (true) { // Check if "uciok" has been received.
        char* response = read_line(fpParentRead);
        if (response == NULL) {
            engine_start_fail_tasks(procId);
        }
        if (strcmp(response, msgUciOk) == strMatch) {
            // Stockfish didn't respond with readyok, it must have failed.
            free(response);
            break; // "uciok" has been received.
        }
        free(response);
    }
}

/* start_stockfish_engine()
 * ------------------------
 * Creates two pipes for communication between this program and the Stockfish
 * engine ran in the child process, redirects file descriptors in both the
 * parent and child process as appropriate, runs Stockfish in the child process
 * and then initialises Stockfish with "isready" and "uci" messages, checking
 * for responses to these messages.
 * Exits if an unexpected system call occurs or if unable to start
 * communication with the Stockfish Engine.
 *
 * engineInfo: A pointer to a struct containing information about the Stockfish
 *             engine that this program makes use of.
 */
void start_stockfish_engine(EngineData* engineInfo)
{
    if (pipe(engineInfo->fdPipeOut) == pipeFail) {
        exit(unexpectedSysCall);
    }
    if (pipe(engineInfo->fdPipeIn) == pipeFail) {
        exit(unexpectedSysCall);
    }

    pid_t procId;
    procId = fork();
    if (procId == forkFail) {
        exit(unexpectedSysCall);
    } else if (procId == 0) {
        // Child process.
        start_stockfish_child_tasks(engineInfo);
    } else {
        // Parent process.
        start_stockfish_parent_tasks(engineInfo, procId);
    }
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

    int fdServ = check_server_port(cmdArgs);
    struct EngineData engineInfo = {0};
    start_stockfish_engine(&engineInfo);
    exit(statusSuccess);
}
