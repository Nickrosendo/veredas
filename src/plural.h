/*
 * plural: which form of a word a count takes, for every count the game shows
 * in words. The choice lives here alone, so a translation changes one place:
 * some languages have no plural, and some, such as Russian, have three forms.
 */
#ifndef VEREDAS_PLURAL_H
#define VEREDAS_PLURAL_H

#include <stdint.h>

/* one for exactly 1, many for any other count, 0 included: "1 kill",
 * "0 kills". Returns the pointer it was given, so nothing is to be freed.
 * Words that do not change in English ("young") go through here too, both
 * forms the same, since they do change in other languages. */
const char *plural(int64_t n, const char *one, const char *many);

#endif
