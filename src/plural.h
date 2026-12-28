/*
 * plural: which form of a word a count takes, the rule of each language the
 * game speaks (lang.h). A phrase writes all its forms, "%d {1:kill|kills}",
 * and the language's rule says which one to show.
 *
 * English, Portuguese and Spanish have two forms and share a rule. Others do
 * not: Chinese has one form, Russian and Polish three. A language like those
 * gets a rule of its own here, and its phrases that many forms.
 */
#ifndef VEREDAS_PLURAL_H
#define VEREDAS_PLURAL_H

#include <stdint.h>

/* 0 for exactly 1, 1 for any other count, 0 included: "1 kill", "0 kills",
 * "0 filhotes". */
int plural_one_other(int64_t n);

#endif
