#include "plural.h"

const char *plural(int64_t n, const char *one, const char *many)
{
    return n == 1 ? one : many;
}
