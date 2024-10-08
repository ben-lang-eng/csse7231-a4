#include <stdio.h>
#include <stdlib.h>

// Global constants
const int const statusSuccess = 0;

int main(int argc, char** argv)
{
    for (int i = 0; i < argc; i++) {
        printf("Arg: %s\n", argv[i]);
    }

    exit(statusSuccess);
}
