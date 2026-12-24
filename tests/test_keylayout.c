#include "test.h"

#include "keylayout.h"

/* Places used below, from the USB key table. */
enum { AT_M = 16, AT_Q = 20, AT_S = 22, AT_W = 26, AT_1 = 30, AT_0 = 39, AT_ENTER = 40,
       AT_SPACE = 44, AT_MINUS = 45, AT_EQUALS = 46, AT_LEFT_BRACKET = 47,
       AT_RIGHT_BRACKET = 48, AT_COMMA = 54, AT_PERIOD = 55, AT_SLASH = 56, AT_F3 = 60 };

/* What the 26 places type, a to z, as SDL reported them on Linux (2026-12-24)
 * or as the layout is printed. */
static const int english[26] = {'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j', 'k', 'l', 'm',
                                'n', 'o', 'p', 'q', 'r', 's', 't', 'u', 'v', 'w', 'x', 'y', 'z'};
static const int french[26] = {'q', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j', 'k', 'l', ',',
                               'n', 'o', 'p', 'a', 'r', 's', 't', 'u', 'v', 'z', 'x', 'y', 'w'};
static const int russian[26] = {0x444, 0x438, 0x441, 0x432, 0x443, 0x430, 0x43f, 0x440, 0x448,
                                0x43e, 0x43b, 0x434, 0x44c, 0x442, 0x449, 0x437, 0x439, 0x43a,
                                0x44b, 0x435, 0x433, 0x43c, 0x446, 0x447, 0x43d, 0x44f};
/* Hebrew types / and ' where q and w are: ASCII, but no letters. */
static const int hebrew[26] = {0x5e9, 0x5e0, 0x5d1, 0x5d2, 0x5e7, 0x5db, 0x5e2, 0x5d9, 0x5df,
                               0x5d7, 0x5dc, 0x5da, 0x5e6, 0x5de, 0x5dd, 0x5e4, '/', 0x5e8,
                               0x5d3, 0x5d0, 0x5d5, 0x5d4, '\'', 0x5e1, 0x5d8, 0x5d6};

static void test_is_latin(void)
{
    CHECK(keylayout_is_latin(english));
    CHECK(keylayout_is_latin(french));
    CHECK(!keylayout_is_latin(russian));
    CHECK(!keylayout_is_latin(hebrew));
}

/* With no Latin letters the place decides, for every key the game uses. */
static void test_not_latin(void)
{
    for (int i = 0; i < KEYLAYOUT_LETTERS; i++) {
        CHECK(keylayout_char(russian[i], KEYLAYOUT_FIRST_LETTER + i, false) == 'a' + i);
        CHECK(keylayout_char(hebrew[i], KEYLAYOUT_FIRST_LETTER + i, false) == 'a' + i);
    }
    CHECK(keylayout_char(0x445, AT_LEFT_BRACKET, false) == '[');
    CHECK(keylayout_char(0x44a, AT_RIGHT_BRACKET, false) == ']');
    CHECK(keylayout_char(0x431, AT_COMMA, false) == ',');
    CHECK(keylayout_char(0x44e, AT_PERIOD, false) == '.');
    /* The Russian key right of them types a full stop, and is ? in the list. */
    CHECK(keylayout_char('.', AT_SLASH, false) == '/');
    CHECK(keylayout_char('-', AT_MINUS, false) == '-');
    CHECK(keylayout_char('=', AT_EQUALS, false) == '=');
    CHECK(keylayout_char('1', AT_1, false) == '1');
    /* Persian and some Arabic layouts type digits of their own. */
    CHECK(keylayout_char(0x6f1, AT_1, false) == '1');
    CHECK(keylayout_char(0x6f0, AT_0, false) == '0');
    /* Keys that type nothing of their own on any layout stay what they are. */
    CHECK(keylayout_char(' ', AT_SPACE, false) == ' ');
    CHECK(keylayout_char('\r', AT_ENTER, false) == '\r');
    CHECK(keylayout_char(0x4000003c, AT_F3, false) == 0);
}

/* On a Latin layout nothing moves: the character typed is the shortcut, and
 * a key with an accented letter is still none. */
static void test_latin(void)
{
    CHECK(keylayout_char('s', AT_S, true) == 's');
    CHECK(keylayout_char(',', AT_M, true) == ',');
    CHECK(keylayout_char('a', AT_Q, true) == 'a');
    CHECK(keylayout_char('z', AT_W, true) == 'z');
    CHECK(keylayout_char(0xfc, AT_LEFT_BRACKET, true) == 0);  /* German */
    CHECK(keylayout_char(0x4000003c, AT_F3, true) == 0);
}

int main(void)
{
    test_is_latin();
    test_not_latin();
    test_latin();
    TEST_SUMMARY();
}
