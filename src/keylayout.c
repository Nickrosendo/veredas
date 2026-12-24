#include "keylayout.h"

bool keylayout_is_latin(const int typed[KEYLAYOUT_LETTERS])
{
    for (int i = 0; i < KEYLAYOUT_LETTERS; i++) {
        if (typed[i] >= 'a' && typed[i] <= 'z') {
            return true;
        }
    }
    return false;
}

int keylayout_char(int typed, int place, bool latin)
{
    /* Two string constants side by side are one; places follow the USB table:
     * the letters, 1 to 0, then - = [ ] from 45 and ; ' ` , . / from 51. */
    static const char letters[] = "abcdefghijklmnopqrstuvwxyz" "1234567890";
    static const char middle[] = "-=[]\\";
    static const char right[] = ";'`,./";
    if (!latin) {
        /* sizeof counts the '\0' at the end too, hence the - 1. */
        if (place >= 4 && place < 4 + (int)sizeof(letters) - 1) {
            return letters[place - 4];
        }
        if (place >= 45 && place < 45 + (int)sizeof(middle) - 1) {
            return middle[place - 45];
        }
        if (place >= 51 && place < 51 + (int)sizeof(right) - 1) {
            return right[place - 51];
        }
    }
    return typed > 0 && typed < 128 ? typed : 0;
}
