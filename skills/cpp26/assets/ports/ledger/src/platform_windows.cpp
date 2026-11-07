module;
#include <cstdio>
#include <fcntl.h>
#include <io.h>
module cppe_ledger.platform;

// The CRT otherwise translates CRLF and can interpret control-Z as end of input.
auto configure_binary_io() -> bool {
    return _setmode(_fileno(stdin), _O_BINARY) != -1 &&
           _setmode(_fileno(stdout), _O_BINARY) != -1 &&
           _setmode(_fileno(stderr), _O_BINARY) != -1;
}
