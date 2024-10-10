#ifndef READLINE_H
#define READLINE_H

#include <stdio.h>

// Read a line from a stream.
// 
// Returns a malloc'd string of characters from the provided stream
// lines are all characters before the next EOF or '\n'
// EOF terminated empty strings are not returned.
// If the stream is closed and there's no more lines returns NULL
char* read_line(FILE* stream);

#endif // READLINE_H
