#!/usr/bin/env python3
"""Makes the page a person reads to approve or correct one language.

Usage, from the repository's root:
    python3 tools/lang_review.py pt-BR OUT.html [NOTES.txt] [PICTURE...]

The page has the English beside the translation, by the place it is seen. A
text can be changed on the page; "Copy my corrections" then gives the changed
ones as "NAME: new text" lines, to be put in the language's file. Changes are
kept by the browser until copied. NOTES.txt holds the translator's questions,
one a line, shown first; pictures are linked, not copied into the page.
"""
import html
import re
import sys
from pathlib import Path

SRC = Path(__file__).resolve().parents[1] / "src"
FILES = {"pt-BR": ("lang_pt_br.c", "Brazilian Portuguese", "pt"),
         "es-419": ("lang_es_419.c", "Latin American Spanish", "es")}
# Where the player sees each source file's texts.
PLACES = {
    "doing.c": "The animal's card: what it is doing",
    "chronicle.c": "The life story, and what happens to the animal followed",
    "notices.c": "Notices",
    "tactics.c": "Family tactics (life story and panel)",
    "actions.c": "Traits a player can give",
    "kind.c": "The animals",
    "lookahead.c": "Why the camera picked an animal",
    "lifepage.c": "The life story page",
    "years.c": "Ages and seasons",
    "weather.c": "Weather",
    "sandbox.c": "Sandbox: messages and the trait menu",
    "skip.c": "After skipping years ahead",
    "compare.c": "Comparing the two branches",
    "app.c": "Start, end of a world, saving and loading",
    "branch.c": "Splitting the world",
    "panel.c": "The panel on the right",
    "keyhelp.c": "The list of keys (?)",
    "fps.c": "The frames counter (F3)",
    "gfx/card.c": "The animal's card: labels and buttons",
    "gfx/death_card.c": "The card when an animal dies",
    "gfx/story_watch.c": "Children and the killer",
    "gfx/favourites.c": "Favourites",
    "gfx/bars.c": "The top line, the bottom bar and the World menu",
    "gfx/menus.c": "Sandbox: menus",
    "gfx/sound_panel.c": "The sound box",
    "gfx/language_panel.c": "The language box",
    "gfx/levels.c": "The levels",
    "gfx/ask.c": "The question before a world ends: buttons",
    "window/window_main.c": "Messages, questions and pages",
    "save.c": "A save that will not open (rare)",
    "watch_store.c": "Saving (rare)",
    "userdir.c": "The saves folder (rare)",
    "worldcode.c": "A world code that will not open (rare)",
}


def phrases(name):
    """{phrase: text} of a language's C file: the strings after each name."""
    text = (SRC / name).read_text()
    found = re.findall(r'\[T_(\w+)\] =\s*((?:"(?:\\.|[^"\\])*"\s*)+)', text)
    return {k: "".join(re.findall(r'"((?:\\.|[^"\\])*)"', v)) for k, v in found}


def english():
    """[(source file, phrase, text)] in the list's order."""
    out, place = [], ""
    for line in (SRC / "lang_en.h").read_text().splitlines():
        head = re.match(r"/\* (\S+\.c) \*/$", line)
        place = head.group(1) if head else place
        row = re.match(r'PHRASE\((\w+), "(.*)"\)$', line)
        if row:
            out.append((place, row.group(1), row.group(2)))
    return out


def shown(text):
    """A text with its blanks and plurals marked."""
    text = html.escape(text, quote=False)
    text = re.sub(r"(%(?:\d\$)?[-+.\d]*(?:ll|z)?[a-z])", r"<b>\1</b>", text)
    return re.sub(r"(\{\d:[^}]*\})", r"<i>\1</i>", text).replace("%%", "%")


STYLE = """
body{font:16px/1.5 system-ui,sans-serif;max-width:1100px;margin:0 auto;padding:24px;color:#1c2230;background:#fbfbf9}
h1{font-size:26px} h2{font-size:19px;margin:36px 0 8px} p,li{max-width:75ch}
table{border-collapse:collapse;width:100%;table-layout:fixed} td{border-top:1px solid #dcdcd4;padding:6px 10px;vertical-align:top;overflow-wrap:anywhere;white-space:pre-wrap}
td+td{background:#fff} td:focus{outline:2px solid #2b6cb0} td.changed{background:#fff4cc}
b{color:#8a4b00;font-weight:600} i{color:#1d6b46;font-style:normal}
.bar{position:sticky;top:0;background:#fbfbf9;padding:10px 0;border-bottom:1px solid #dcdcd4;display:flex;gap:12px;align-items:center;flex-wrap:wrap}
button,input{font:inherit;padding:6px 12px} input{flex:1;min-width:200px} img{max-width:100%;border:1px solid #ccc;margin:6px 0}
"""
SCRIPT = """
const key='veredas-review-'+document.documentElement.lang, kept=JSON.parse(localStorage.getItem(key)||'{}');
const cells=[...document.querySelectorAll('td[data-name]')], count=document.getElementById('count');
function mark(){count.textContent=Object.keys(kept).length+' corrected';}
for(const c of cells){c.dataset.was=c.textContent;if(kept[c.dataset.name]!==undefined){c.textContent=kept[c.dataset.name];c.classList.add('changed');}
 c.addEventListener('input',()=>{const t=c.textContent;if(t===c.dataset.was)delete kept[c.dataset.name];else kept[c.dataset.name]=t;
  c.classList.toggle('changed',t!==c.dataset.was);localStorage.setItem(key,JSON.stringify(kept));mark();});}
document.getElementById('copy').onclick=()=>{const t=Object.entries(kept).map(([k,v])=>k+': '+v).join('\\n')||'No corrections.';
 navigator.clipboard.writeText(t).then(()=>{count.textContent='copied';},()=>{prompt('Copy this:',t);});};
document.getElementById('find').oninput=e=>{const q=e.target.value.toLowerCase();for(const r of document.querySelectorAll('tr'))r.hidden=q&&!r.textContent.toLowerCase().includes(q);};
mark();
"""


def main():
    if len(sys.argv) < 3 or sys.argv[1] not in FILES:
        sys.exit(__doc__)
    name, language, tag = FILES[sys.argv[1]]
    own, rows = phrases(name), english()
    missing = [k for _, k, _ in rows if k not in own]
    if missing:
        sys.exit("missing: " + ", ".join(missing))
    out = [f'<!DOCTYPE html><html lang="{tag}"><meta charset="utf-8">'
           f'<meta name="viewport" content="width=device-width"><title>Veredas in {language}</title>'
           f"<style>{STYLE}</style><h1>Veredas in {language}: to approve or correct</h1>"
           f"<p>All {len(rows)} texts of the window, written by AI and <strong>not approved yet</strong>. "
           "Click a translation to change it. When done, press the button and send the copied lines back.</p>"
           "<ul><li><b>%s</b> is a name or a word, <b>%d</b> a number: keep them. <b>%2$s</b> is the second "
           "one of the English, for another order.</li><li><i>{1:one|many}</i> gives the word for one and for "
           "more than one.</li><li>An animal is always masculine, whatever its kind.</li></ul>"]
    if len(sys.argv) > 3:
        notes = Path(sys.argv[3]).read_text().strip().splitlines()
        out.append("<h2>Look at these first</h2><ul>" +
                   "".join(f"<li>{html.escape(n)}</li>" for n in notes) + "</ul>")
    if len(sys.argv) > 4:
        out.append("<h2>On the screen</h2>" +
                   "".join(f'<img loading="lazy" src="{html.escape(p)}" alt="">' for p in sys.argv[4:]))
    out.append('<div class="bar"><button id="copy">Copy my corrections</button><span id="count"></span>'
               '<input id="find" placeholder="find a text"></div>')
    place = None
    for where, key, text in rows:
        if where != place:
            out.append(("</table>" if place else "") + f"<h2>{PLACES.get(where, where)}</h2><table>")
            place = where
        out.append(f"<tr><td>{shown(text)}</td>"
                   f'<td contenteditable="plaintext-only" data-name="{key}">{shown(own[key])}</td></tr>')
    out.append(f"</table><script>{SCRIPT}</script></html>")
    Path(sys.argv[2]).write_text("\n".join(out))
    print(f"wrote {sys.argv[2]}: {len(rows)} texts")


if __name__ == "__main__":
    main()
