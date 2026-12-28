# The game's languages

The window speaks English, Brazilian Portuguese (`pt-BR`) and Latin American
Spanish (`es-419`). World menu, language, changes it while playing; the choice
is kept in `language.txt`, beside the sound settings. `--language pt-BR` uses
one for a single run.

The Portuguese and Spanish texts were written by AI and are **not yet approved
by a person**.

## Where the words are

| File | What |
|---|---|
| `src/lang_en.h` | every phrase in English: `PHRASE(NAME, "text")` |
| `src/lang_pt_br.c`, `src/lang_es_419.c` | the same names in the other languages |
| `src/lang.h`, `src/lang.c` | how a phrase is picked and its blanks filled |
| `src/plural.c` | which form a word takes for a count, by language |

## Writing a phrase

- **Blanks** are printf's: `%s` a name or word, `%d` `%u` a whole number,
  `%.1f` a number with decimals (the comma or dot is the language's own).
  Keep each one exactly as in English.
- **Another order:** number every blank of the phrase. `%2$s` is the English
  phrase's second blank: `"%1$s y {2:otro animal huyen|otros %2$d animales huyen} de %3$s"`.
- **Plurals:** `{1:filhote|filhotes}` is the form for one and for more than one
  of blank 1. Inside the braces, blanks are always numbered.
- **Spaces at the start** are the line's margin. Keep them.
- **Keys** in brackets, `(Esc)`, `(t)`, are what the player presses. Keep them.
- **Length:** the panel has 16 letters for a label and its number, the card
  about 20 a line. `tests/test_lang_fit.c` says what is too long.

`make test` fails when a phrase is missing, its blanks or keys differ from the
English, a letter is not in the font, or a text does not fit its place.

## Adding a language

1. Copy `src/lang_pt_br.c`, change its first lines, translate the texts.
2. Add its `LANGUAGE_` value and table name in `src/lang.h`, and its line in
   the list in `src/lang.c`.
3. A new plural rule, if it needs one, goes in `src/plural.c`.
4. Letters beyond western Europe's: add their range in
   `tools/font/bdf_to_c.py`, `glyph_of` in `src/gfx/text.c` and `TEXT_GLYPHS`
   in `src/gfx/text.h`. The font has Polish, Turkish and Russian; Chinese,
   Japanese and Korean need a second, wider font.

## Rules for both translations

- **An animal is "o animal", "el animal".** What is said of one is masculine
  whatever its kind: "foi morto", "está muerto", "o Gigante".
- **Names** of animals and families stay as they are, in Latin letters.
- The player is "você" in Portuguese and "tú" in Spanish, never "vos" or
  "vosotros".
- Short and plain, no exclamation marks. A thing has one word everywhere.
- "Sandbox" and "Veredas" are not translated. Key names on the keyboard
  (Esc, Enter, Tab, Page Up) are not either; "space" and "arrows" are.

## Glossary

| English | Portuguese | Spanish | Note |
|---|---|---|---|
| Documentary | Documentário | Documental | the watching mode |
| Sandbox | Sandbox | Sandbox | the changing mode |
| card | ficha | ficha | the followed animal's panel |
| Story | História | Historia | an animal's life page |
| notices | avisos | avisos | |
| follow, let go | seguir, soltar | seguir, soltar | |
| favourite | favorito | favorito | |
| family | família | familia | |
| child, young | filhote | cría | |
| partner | par | pareja | |
| founder | fundador | fundador | an animal the world began with |
| hunter | caçador | cazador | |
| top hunter | caçador alfa | cazador alfa | |
| plant-eater, meat-eater | herbívoro, carnívoro | herbívoro, carnívoro | |
| kill (counted) | abate | presa | "3 abates", "3 presas" |
| killer | quem matou | quien lo mató | |
| herd | manada | manada | |
| flyer, walker | voador, animal terrestre | volador, animal terrestre | |
| shoal | cardume | cardumen | |
| tactic | tática | táctica | |
| trait | traço | rasgo | |
| bundle | pacote | paquete | several traits at once |
| armour | couraça | coraza | |
| temper | temperamento | temperamento | |
| lifespan | longevidade | longevidad | |
| night eyes | visão noturna | visión nocturna | |
| grounds (season's) | terras | tierras | |
| branch | ramo | rama | one half of a split world |
| split | dividir | dividir | |
| skip ahead | pular adiante | saltar adelante | |
| new start | recomeço | reinicio | |
| wildness | variação | variación | how much bodies change |
| jump (of a trait) | salto | salto | |
| world code | código do mundo | código del mundo | |
| save (the file) | jogo salvo | partida | |
| seed | semente | semilla | |
| underwater | debaixo d'água | bajo el agua | |
