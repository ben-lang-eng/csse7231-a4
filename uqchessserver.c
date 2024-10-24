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

// Client handling thread constants.
const char* const msgUciNewGame = "ucinewgame\n";
const int lenMsgUciNewGame = 11;
const char* const startInMsg = "start ";
const int lenStartInMsg = 6;
const char* const computerInMsg = "computer ";
const int lenComputerInMsg = 9;
const char* const humanInMsg = "human ";
const int lenHumanInMsg = 6;
const char* const blackInMsg = "black";
const char* const whiteInMsg = "white";
const char* const eitherInMsg = "either";
const char* const startedOutMsg = "started ";
const char* const errorOutMsg = "error ";
const char* const engineFailMsg = "engine";
const char* const invalidCommandMsg = "command";
const char* const gameNotInProgressMsg = "game";
const char* const notYourTurnMsg = "turn";
const char* const invalidMoveMsg = "move";

// Other global constants.
const int strMatch = 0;
const int maxBufferSize = 80;
const char* const readMode = "r";
const char* const writeMode = "w";

// Contains information for valid command line arguments.
typedef struct CommandArgs {
    bool listenOnGiven;
    char* port; // The localhost port the server is listening on.
    // The number of simultaneous client connections to be permitted.
    uint16_t listeningOn;
    bool maxClientsGiven;
    int maxClients;
} CommandArgs;

typedef struct EngineData {
    int fdPipeOut[2];
    int fdPipeIn[2];
    pid_t childProc;
    pthread_mutex_t lock;
} EngineData;

typedef struct ServerData {
    struct CommandArgs cmdArgs;
    struct EngineData engineInfo;
    int numClients;
    int* fdSockets;
    // Array of client sockets, message all clients if Stockfish dead.
    // A locked statistics struct.
    // An array of available games?
    // An array of gamestates?
    int fdServer;
} ServerData;

typedef struct ClientData {
    // Consider adding a struct pointer to ServerData here.
    struct ServerData* serverInfo;
    struct StockFishGameState* sfStatusGame;
    struct GameState* statusGame;
    struct EngineData* engineInfo;
    int fdSocket;
    bool versusComputer;
    bool isWhite;
    bool isBlack;
    bool isStarted;
    bool isFinished;
    bool isClientTurn;
} ClientData;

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
    if (!cmdArgs->maxClientsGiven) {
        cmdArgs->maxClients = limitMaxClients;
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
int check_server_port(CommandArgs* cmdArgs)
{
    char* listenToPort = (char*)portZero;
    // Check if port is zero or absent. If absent, assign ephemeral port.
    if (cmdArgs->listenOnGiven) {
        listenToPort = cmdArgs->port;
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
        exit_port_check_fail(*cmdArgs);
    }

    // create a socket and bind it to an address/port
    int serv = socket(AF_INET, SOCK_STREAM, 0); // 0 == default stream protocol
    if (bind(serv, ai->ai_addr, sizeof(struct sockaddr))) {
        freeaddrinfo(ai);
        exit_port_check_fail(*cmdArgs);
    }

    struct sockaddr_in ad;
    memset(&ad, 0, sizeof(struct sockaddr_in));
    socklen_t len = sizeof(struct sockaddr_in);
    if (getsockname(serv, (struct sockaddr*)&ad, &len)) {
        freeaddrinfo(ai);
        exit_port_check_fail(*cmdArgs);
    }

    cmdArgs->listeningOn = ntohs(ad.sin_port);

    freeaddrinfo(ai);
    if (listen(serv, limitConnectionRequests) < 0) {
        // Up to 10 connection requests can queue
        // (Reality on moss is that this queue length parameter is ignored).
        freeaddrinfo(ai);
        exit_port_check_fail(*cmdArgs);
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
    FILE* fpParentRead = fdopen(dup(engineInfo->fdPipeIn[readEnd]), readMode);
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
    fclose(fpParentRead);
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
    pthread_mutex_lock(&engineInfo->lock);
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
    pthread_mutex_unlock(&engineInfo->lock);
}

/* write_to_stockfish()
 * --------------------
 * Writes the given message to the Stockfish engine. Exits the thread if
 * unable to write to Stockfish.
 *
 * clientinfo: a struct pointer containing information for a client handling
 *             thread. contains the game state in stockfish format, information
 *             about the stockfish engine and the client socket.
 * message: The message to send to StockFish.
 */
void write_to_stockfish(ClientData* clientInfo, char* message)
{
    EngineData engineInfo = clientInfo->serverInfo->engineInfo;
    pthread_mutex_lock(&engineInfo.lock);
    int lenMessage = strlen(message);

    if (write(engineInfo.fdPipeOut[writeEnd], message, lenMessage)
            != lenMessage) {
        // Error encountered when writing the message to Stockfish.
        free(clientInfo);
        pthread_mutex_unlock(&engineInfo.lock);
        pthread_exit(NULL);
    }
    pthread_mutex_unlock(&engineInfo.lock);
}

void send_to_client(ClientData* clientInfo, char* message)
{
    int fdSocket = clientInfo->fdSocket;
    int fdSocketCopy = dup(fdSocket);
    FILE* fpSocket = fdopen(fdSocketCopy, writeMode);
    if (fpSocket == NULL) {
        // Consider how freeing dynamically allocated memory needs to be done
        // here.
        free(clientInfo);
        pthread_exit(NULL);
    }

    fprintf(fpSocket, "%s\n", message);
    fflush(fpSocket);
    fclose(fpSocket);
}

/* check_client_stockfish_comms()
 * ------------------------------
 * Checks if the client is able to send the "ucinewgame" and "isready" messages
 * to Stockfish. Checks that Stockfish responds with "readyok", exits the
 * thread if the check fails.
 *
 * clientInfo: A struct pointer containing information for a client handling
 *             thread. Contains the game state in Stockfish format, information
 *             about the Stockfish engine and the client socket.
 */
void check_client_stockfish_comms(ClientData* clientInfo)
{
    // REF: Learned how to cast a const char* const to a char* here:
    // REF: https://stackoverflow.com/questions/25549562/
    // REF: how-to-convert-const-char-to-char-in-c
    write_to_stockfish(clientInfo, (char*)msgUciNewGame);
    //  Write "isready" to Stockfish.
    write_to_stockfish(clientInfo, (char*)msgIsReady);
    EngineData engineInfo = clientInfo->serverInfo->engineInfo;
    pthread_mutex_lock(&engineInfo.lock);
    // Keep reading until EOF or "readyok" is received.
    FILE* fpParentRead = fdopen(dup(engineInfo.fdPipeIn[readEnd]), readMode);
    while (true) {
        char* response = read_line(fpParentRead);
        if (response == NULL) {
            // Stockfish didn't respond with readyok, it must have failed.
            pthread_mutex_unlock(&engineInfo.lock);
            pthread_exit(NULL);
        }
        if (strcmp(response, msgReadyOk) == strMatch) {
            free(response);
            break; // "readyok" has been recieved.
        }
        free(response);
    }
    fclose(fpParentRead);
    pthread_mutex_unlock(&engineInfo.lock);
}

/* client_sent_invalid_cmd()
 * -------------------------
 * Called when the client has sent an invalid command to the server.
 * Creates the string "error command" and sends it to the client.
 *
 * clientinfo: a struct pointer containing information for a client handling
 *             thread. contains the game state in stockfish format, information
 *             about the stockfish engine and the client socket.
 */
void client_sent_invalid_cmd(ClientData* clientInfo)
{
    char message[maxBufferSize];
    strcpy(message, errorOutMsg);
    strcat(message, invalidCommandMsg);
    send_to_client(clientInfo, message);
}

/* handle_client_disconnected()
 * ----------------------------
 * Called when the client has disconnected from the server.
 * Frees dynamically allocated memory, closes the file stream to the client
 * and exits the thread.
 *
 * clientinfo: a struct pointer containing information for a client handling
 *             thread. contains the game state in stockfish format, information
 *             about the stockfish engine and the client socket.
 */
void handle_client_disconnect(ClientData* clientInfo, FILE* fpClient)
{
    free(clientInfo); // The struct itself has been malloc'ed.
    fclose(fpClient);
    pthread_exit(NULL);
}

/* check_client_start_message()
 * ----------------------------
 * Checks the start message sent by the client to uqchessserver.
 *
 * clientinfo: a struct pointer containing information for a client handling
 *             thread. contains the game state in stockfish format, information
 *             about the stockfish engine and the client socket.
 * fpClient: A file stream to the client's socket.
 */
void check_client_start_message(ClientData* clientInfo, FILE* fpClient)
{
    char* response = read_line(fpClient);
    char message[maxBufferSize];
    if (response == NULL) { // Client has disconnected.
        handle_client_disconnect(clientInfo, fpClient);
    }
    char* copyResponse = response;
    if (strncmp(response, startInMsg, lenStartInMsg) != strMatch) {
        client_sent_invalid_cmd(clientInfo);
        return;
    }
    response += lenStartInMsg;
    if (strncmp(response, computerInMsg, lenComputerInMsg) == strMatch) {
        clientInfo->versusComputer = true; // Playing against the computer.
        response += lenComputerInMsg;
    } else if (strncmp(response, humanInMsg, lenHumanInMsg) == strMatch) {
        response += lenHumanInMsg; // Playing against a human.
    } else { // What needs to be done if the client sends an invalid message?
    }

    if (strcmp(response, blackInMsg) == strMatch) {
        clientInfo->isBlack = true; // Playing as black.
    } else if (strcmp(response, whiteInMsg) == strMatch) {
        // Playing as white.
        clientInfo->isWhite = true;
        clientInfo->isClientTurn = true;
    } else if (strcmp(response, eitherInMsg) == strMatch) {
        // Playing as either.
    } else {
        // What needs to be done if the client sends an invalid message?
        // Client didn't give "black", "white" or "either".
        strcpy(message, errorOutMsg);
        strcat(message, invalidCommandMsg);
        send_to_client(clientInfo, message);
        return;
    }
    // If versus a computer and stating "either", this is illegal.
    strcpy(message, startedOutMsg);
    if (clientInfo->versusComputer && clientInfo->isBlack) {
        strcat(message, blackInMsg);
        clientInfo->isStarted = true;
    } else if (clientInfo->versusComputer && clientInfo->isWhite) {
        strcat(message, whiteInMsg);
        clientInfo->isStarted = true;
    }
    if (clientInfo->isStarted) {
        send_to_client(clientInfo, message);
    }
    free(copyResponse);
}

/* handle_client()
 * ---------------
 * A start routine for clientHandlingThread.
 * Checks if the client can communicate with Stockfish.
 * Listens to the client for the start command.
 *
 * arg: Contains a ClientData struct pointer. ClientData is a struct
 * containing containing information for a client handling thread. Contains
 * the game state in Stockfish format, information about the Stockfish
 * engine and the client socket.
 */
void* handle_client(void* arg)
{
    ClientData* clientInfo = (ClientData*)arg;

    int fdSocket = clientInfo->fdSocket;
    int fdSocketCopy = dup(fdSocket);
    FILE* fpClient = fdopen(fdSocketCopy, readMode);
    if (fpClient == NULL) {
        free(clientInfo);
        pthread_exit(NULL);
    }
    while (true) {
        // Check if the game has started.
        if (!clientInfo->isStarted) {
            check_client_start_message(clientInfo, fpClient);
            continue;
        }
    }
    fclose(fpClient);

    free(clientInfo); // The struct itself has been malloc'ed.
    return NULL;
}

/* process_connections()
 * ---------------------
 * Repeatedly accepts connections from clients up the the specified limit.
 * Spawns a new client handling thread for each successful connection.
 *
 * serverInfo: A pointer to a struct containing information that all threads
 *             need to access. Includes the command line arguments given,
 *             information about the Stockfish engine, the current number of
 *             active clients and the file descriptor of the server socket.
 */
void process_connections(ServerData* serverInfo)
{
    int fdSocket;
    struct sockaddr_in fromAddr;
    socklen_t fromAddrSize;

    // Repeatedly accept connections and process data (capitalise)
    while (true) {
        // Need to block indefinitely until another client leaves.
        if (serverInfo->numClients > serverInfo->cmdArgs.maxClients) {
            continue;
        }
        fromAddrSize = sizeof(struct sockaddr_in);
        // Block, waiting for a new connection. (fromAddr will be populated
        // with address of client)
        fdSocket = accept(serverInfo->fdServer, (struct sockaddr*)&fromAddr,
                &fromAddrSize);
        if (fdSocket < 0) {
            exit(unexpectedSysCall);
        }

        // Turn our client address into a hostname and print out both
        // the address and hostname as well as the port number
        char hostname[NI_MAXHOST];
        int error = getnameinfo((struct sockaddr*)&fromAddr, fromAddrSize,
                hostname, NI_MAXHOST, NULL, 0, 0);
        if (error) {
            exit(unexpectedSysCall);
        }

        // Create a thread to deal with client
        ClientData* clientInfo = calloc(1, sizeof(ClientData));
        clientInfo->serverInfo = serverInfo;
        clientInfo->fdSocket = fdSocket;
        pthread_t clientHandlingThread;
        pthread_create(&clientHandlingThread, NULL, handle_client, clientInfo);
        pthread_detach(clientHandlingThread);
    }
}

/* build_server_data()
 * -------------------
 * Initialises a ServerData struct.
 *
 * serverInfo: A pointer to a struct containing information that the server
 *             and all threads need to access. Includes the command line
 *             arguments given, information about the Stockfish engine, the
 *             current number of active clients and the file descriptor of
 * the server socket. cmdArgs: A pointer to a struct containing information
 * pertaining to the command line arguments given. engineInfo: A pointer to
 * a struct containing information about the Stockfish engine that this
 * program makes use of. fdServer: A file descriptor of the server's socket.
 */
void build_server_data(ServerData* serverInfo, CommandArgs cmdArgs,
        EngineData engineInfo, int fdServer)
{
    serverInfo->cmdArgs = cmdArgs;
    serverInfo->engineInfo = engineInfo;
    serverInfo->fdServer = fdServer;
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
    // Track the state of the engine, start the engine.
    struct EngineData engineInfo = {0};
    pthread_mutex_init(&engineInfo.lock, NULL);
    start_stockfish_engine(&engineInfo);
    // Check the server port, print the port being listened on and flush.
    int fdServer = check_server_port(&cmdArgs);
    fprintf(stderr, "%u\n", cmdArgs.listeningOn);
    fflush(stderr);

    // Get uqchessserver to accept connections.
    struct ServerData serverInfo = {0};
    build_server_data(&serverInfo, cmdArgs, engineInfo, fdServer);
    process_connections(&serverInfo);

    exit(statusSuccess);
}
