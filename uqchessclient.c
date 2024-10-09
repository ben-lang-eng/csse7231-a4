#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>

// Exit codes.
const int statusSuccess = 0;
const int statusInvalidCmdArgs = 5;

// stdout messages.

// stderror messages.
const char* const invalidCmdArgsError
        = "Usage: uqchessclient port [--versus machine|human]"
          " [--col black|white]\n";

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
    struct CommandArgs cmdArgs;
    memset(&cmdArgs, 0, sizeof(CommandArgs));
    handle_cmd_args(&cmdArgs, argc, argv);

    // Get user input, check if it is valid.
    exit(statusSuccess);
}
