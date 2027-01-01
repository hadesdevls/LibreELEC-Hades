# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The files of the page for a phone, read and not run: its texts are whole in every language, the page asks for no text
# that there is not, and nothing in it would be refused by its own policy, makes a page out of a text, or goes anywhere
# else. With the source of Kodi: what the page may ask for is what Kodi takes, one by one (Orders.h).
# usage: page_check.py <page folder> [<the source of Kodi>]
import json
import os
import re
import sys

root = sys.argv[1]
failed = checks = 0


def check(good, what):
    global failed, checks
    checks += 1
    if not good:
        failed += 1
        print('FAIL: ' + what, flush=True)


def read(name):
    with open(os.path.join(root, name), encoding='utf-8') as f:
        return f.read()


def once(pairs):
    keys = [k for k, _ in pairs]
    check(len(keys) == len(set(keys)), 'texts: twice in one file: %s' % sorted(k for k in keys if keys.count(k) > 1))
    return dict(pairs)


files = sorted(os.listdir(root))
scripts = {f: read(f) for f in files if f.endswith('.js') and f != 'noble.js'}
check(len(scripts) >= 10, 'files: the scripts of the page')

# ---- the languages
index = json.loads(read('lang/index.json'))
have = {f[:-5] for f in os.listdir(os.path.join(root, 'lang'))} - {'index'}
check([l['code'] for l in index][:1] == ['en_gb'], 'languages: English first: it is what is left when nothing else fits')
check({l['code'] for l in index} == have and len(index) == len(have), 'languages: the list and the files: %s' %
      sorted({l['code'] for l in index} ^ have))
also = [a for l in index for a in l.get('also', [])]
check(len(also) == len(set(also)) and all(re.fullmatch('[a-z]{2,3}(-[a-z]{4})?(-([a-z]{2}|[0-9]{3}))?', a) for a in also), 'languages: who else reads one')
for name in {l['code'].split('_')[0] for l in index}:
    check(sum(l['code'].split('_')[0] == name for l in index) == 1 or name == 'en' or name in also,
          'languages: several of %s, and none is for who asks for it alone' % name)
check({l['code'] for l in index if l.get('rtl')} == {l['code'] for l in index} & {'ar_sa', 'fa_af', 'fa_ir', 'he_il'}, 'languages: which are written from the right')
check(len({l['name'] for l in index}) == len(index), 'languages: two with the same name')
for l in index:
    check(re.fullmatch(r'[a-z]{2,3}(_[a-z]{2}(@latin)?)?', l['code']) and l['name'].strip() == l['name'] != '' and
          l.get('rtl', True) is True and set(l) <= {'code', 'name', 'also', 'rtl'}, 'languages: %s' % l)
english = json.loads(read('lang/en_gb.json'), object_pairs_hook=once)


def marks(text):
    return sorted(re.findall(r'\{\w+\}', text))


check(len(have) >= 72, 'languages: a complete catalog is missing')
if len(sys.argv) > 2:
    overlays = os.path.join(sys.argv[2], 'system/language-overlay')
    expected = {'en_gb'} | {name.split('.', 2)[2] for name in os.listdir(overlays)
                            if name.startswith('resource.language.') and
                            os.path.isfile(os.path.join(overlays, name, 'strings.po'))}
    check(have == expected, 'languages: differences from Kodi: %s' % sorted(have ^ expected))

for code in sorted(have):
    texts = json.loads(read('lang/%s.json' % code), object_pairs_hook=once)
    check(list(texts) == list(english), 'texts: %s has not the texts of English, in their order: %s' %
          (code, sorted(set(texts) ^ set(english))))
    check(texts.get('hand.scene') and texts['hand.scene'] in texts.get('last.why', ''),
          'texts: %s: the guide must use the name of the scene control' % code)
    for label in ('ok', 'back'):
        check(label in texts and texts[label] in texts.get('nav.how', ''), 'texts: %s: direct navigation must name %s as on the remote' % (code, label))
    for key, text in texts.items():
        check(isinstance(text, str) and text.strip() == text != '', 'texts: %s: %s is empty or has spaces around' % (code, key))
        check(marks(text) == marks(english.get(key, '')), 'texts: %s: %s has not the marks of English' % (code, key))
        check(not re.search(r'<[a-z/]|&[a-z]+;|[\x00-\x1f]', text), 'texts: %s: %s has something that is not text' % (code, key))

# ---- what the page asks for: t('key'), and the names that it gives to t() later
code = re.sub(r'/\*.*?\*/', '', re.sub(r'(?m)^\s*//.*$', '', '\n'.join(scripts.values())), flags=re.S)
asked = set(re.findall(r"\bt\(\s*'([^']+)'", code)) | set(re.findall(r"\bt\([^()]*\? '([^']+)' :", code)) | set(
    re.findall(r"\bt\([^()]*\? '[^']+' : '([^']+)'", code))
named = set(re.findall(r"'([a-z][a-z.0-9]*)'", code)) | set(re.findall(r"\bt\(`(\w+)\.\$\{", code))
check(len(asked) > 60, 'texts: what the page asks for')
for key in sorted(asked):
    check(key in english, 'texts: the page asks for %s, and there is none' % key)
for key in english:
    # (level.*: by the permission of the phone; f.*: by a code of the player, that signal_words.py goes through one by one;
    # and *.pc: the same on a computer, where it is said otherwise)
    check((key[:-3] if key.endswith('.pc') and key[:-3] in english else key) in named or key.startswith(('level.', 'f.')),
          'texts: nobody asks for %s' % key)
# (on a computer t('x') gives x.pc: a text of its own with such a name would take the place of the other)
for key in sorted(asked | named):
    check(not key.endswith('.pc') or key not in english, 'texts: %s is the way to say %s on a computer, and it is asked for by name' % (key, key[:-3]))
for level in ('guest', 'remote', 'picture', 'administer'):
    check('level.' + level in english, 'texts: the permission ' + level)

# ---- what its own policy would refuse, what makes a page of a text, and what goes elsewhere
html = read('index.html')
check(not re.search(r'<style|<script(?![^>]*\ssrc=)|\sstyle=|\son\w+=|javascript:', html), 'policy: something inline in index.html')
# (all that page.js needs is asked for at once: one that is not in the list would come later, one too many for nothing)
always, ahead = ['page.js'], re.findall(r'<link rel="modulepreload" href="/([^"]+)">', html)
for name in always:
    always += [f for f in re.findall(r"^\s*import\b[^;(]*?'\./([^']+)'", scripts.get(name, ''), re.M) if f not in always]
check(sorted(ahead) == sorted(always), 'files: asked for at once, and what is always needed: %s' % sorted(set(ahead) ^ set(always)))
OF_THE_BROWSER = set('''if for while switch catch return import super function constructor
    AbortController Array ArrayBuffer Blob DataView Date Error Event Float32Array Image Int16Array IntersectionObserver Map Number OfflineAudioContext Path2D
    Promise ResizeObserver Set String TextDecoder TextEncoder URL Uint16Array Uint8Array WeakMap addEventListener atob btoa cancelAnimationFrame clearInterval clearTimeout
    createImageBitmap fetch getComputedStyle matchMedia open
    encodeURIComponent parseFloat parseInt queueMicrotask removeEventListener requestAnimationFrame requestIdleCallback scrollTo setInterval setTimeout'''.split())
for name, text in scripts.items():
    bare = re.sub(r'(?m)^\s*//.*$', '', text)
    for bad in ('innerHTML', 'outerHTML', 'insertAdjacentHTML', 'document.write', 'eval(', 'new Function', 'srcdoc', "'style'", '"style"',
                'DOMParser', 'createContextualFragment', 'console.'):
        check(bad not in bare, 'policy: %s in %s' % (bad, name))
    # (as an attribute it is refused by the policy, and what it says is lost: node.style is how it is said. 'unit' is of a number)
    check(not re.search(r"\bstyle: (?!'unit')", bare), 'policy: a style as an attribute in %s' % name)
    for address in re.findall(r"https?://[^'\"\s`]+", bare):
        check(address == 'http://www.w3.org/2000/svg', 'elsewhere: %s in %s' % (address, name))
    for file in re.findall(r"from '([^']+)'|import\('([^']+)'\)", bare):
        file = file[0] or file[1]
        check(file.startswith('./') and (file[2:] in files or file[2:] == 'noble.js'), 'files: %s asks for %s' % (name, file))
    check('\r' not in text and all(len(line) <= 150 for line in text.split('\n')), 'files: the lines of %s' % name)
    # what is called is of the browser or has been taken from the file that has it: a browser says so only when it gets there
    words = re.sub(r"'(?:\\.|[^'\\\n])*'|/(?![*/ ])(?:\\.|\[(?:\\.|[^\]\\\n])*\]|[^/\\\n\[])+/[a-z]*(?=[,.;)])", '0', re.sub(r'/\*.*?\*/', '', bare, flags=re.S))
    for called in sorted(set(re.findall(r'(?<![\w$.:`])([A-Za-z_$][\w$]*)\(', words)) - OF_THE_BROWSER):
        one = re.escape(called)
        check(re.search(r'(?<![\w$.])%s(?![\w$(])|\bfunction\*? %s\(|(?<![\w$.])%s\((?:[^()]|\([^()]*\))*\) \{' % (one, one, one), words),
              'files: %s calls %s, and has not taken it from anywhere' % (name, called))
# (a name that a file asks another for, and that one does not give, stops all of the page there, and only then)
gives = {name: set(re.findall(r'(?m)^export (?:async )?(?:function\*?|const|let|class) ([\w$]+)', text)) |
         {more for all_ in re.findall(r'(?m)^export (?:const|let) (.*;)', text) for more in re.findall(r', ([\w$]+) = ', all_)}
         for name, text in scripts.items()}
for name, text in scripts.items():
    for taken, file in re.findall(r"(?m)^import \{([^}]+)\} from '\./([^']+)'", text):
        for one in taken.split(','):
            check(file == 'noble.js' or one.split(' as ')[0].strip() in gives.get(file, ()), 'files: %s takes %s from %s, that does not give it' % (name, one.strip(), file))
for name in ('index.html', 'page.css', 'mark.svg'):
    for address in re.findall(r"(?:https?:)?//[^'\"\s)]+", re.sub(r'<!--.*?-->|/\*.*?\*/', '', read(name), flags=re.S)):
        check(address == 'http://www.w3.org/2000/svg', 'elsewhere: %s in %s' % (address, name))
for file in re.findall(r'(?:src|href)="/([^"]+)"', html) + re.findall(r'url\(/([^)]+)\)', read('page.css')):
    check(file in files or file in ('jost.ttf', 'noble.js'), 'files: the page asks for %s' % file)
for name in files:
    check(name == 'lang' or re.fullmatch(r'[a-z0-9_@.-]+\.(html|css|js|svg|png|json|ttf|md|txt|glsl)', name), 'files: the porter does not give %s' % name)

# ---- a mode is written in the figures of the language: 60.000 Hz is sixty thousand in half of them (mode() of text.js)
modes = [re.search(r"\b(?:written|nice)\((?:f\[')?$", code[:m.start()]) for m in re.finditer(r'\bout\.mode\b', code)]
check(len(modes) > 1 and all(modes) and len(re.findall(r"mode as (?:written|nice)\} from '\./text\.js'", code)) == 3,
      'figures: a mode as the player writes it')

# ---- left and right belong to the start and the end of a line, but in what does not turn with it
css = re.sub(r'/\*.*?\*/', '', read('page.css'), flags=re.S)
TURNS_NOT = r'\.(ecl|huge|track|bead|tip|trans|hub|sun|volk|vols|ring|bar|disc|tag|cut|hall|log|ears|around)\b|\.dark \.btn|\.bare|#say|\.lost|\.hero:after|@|:root'
for rule in re.findall(r'([^{}]+)\{([^{}]*)\}', css):
    if re.search(r'(^|;|\s)(left|right|margin-left|margin-right|padding-left|padding-right|text-align:(left|right))\s*:', rule[1]) or \
            re.search(r'text-align:(left|right)', rule[1]):
        check(re.search(TURNS_NOT, rule[0]), 'sides: %s does not turn with the language' % rule[0].strip())

# ---- the orders: the numbers and what goes with each, as Kodi has them
if len(sys.argv) > 2:
    with open(os.path.join(sys.argv[2], 'xbmc/network/hadesweb/Orders.h'), encoding='utf-8') as f:
        orders = f.read()
    numbers = {n: int(v) for n, v in re.findall(r'(?m)^  ([A-Z_]+) = (\d+),', orders)}
    kinds = {'NONE': None, 'NUMBER': 'number', 'WORDS': 'text', 'NAMED': 'named', 'PIECE': 'piece'}
    theirs = {numbers[op]: kinds[arg] for op, arg in re.findall(r'Rule\{Op::(\w+), Level::\w+, Arg::(\w+),', orders)}
    ours = {int(n): kind or None for _, n, kind in re.findall(r"(\w+): \[(\d+)(?:, (?:'(\w+)'|null))?", re.search(
        r'export const OPS = \{(.*?)\n\};', scripts['channel.js'], re.S)[1])}
    check(len(theirs) > 80, 'orders: the table of Kodi')
    for n in sorted(set(theirs) | set(ours)):
        check(n in theirs and n in ours and theirs[n] == ours[n], 'orders: %d is %s in Kodi and %s here' % (n, theirs.get(n, 'nothing'),
                                                                                                            ours.get(n, 'nothing')))
    asked = set(re.findall(r"\b(?:act|order|pull|send)\('(\w+)'", code)) | set(re.findall(r"\b(?:act|order|pull|send)\([^()]*\? '(\w+)' : '\w+'", code))
    names = set(re.findall(r"(\w+): \[\d+", re.search(r'export const OPS = \{(.*?)\n\};', scripts['channel.js'], re.S)[1]))
    nav = re.search(r"const NAVIGATION = \[([^\]]+)\]", scripts['link.js'])
    buttons = ['up', 'down', 'left', 'right', 'ok', 'back']
    check(nav and re.findall(r"'(\w+)'", nav[1]) == buttons, 'navigation: only the six keys of the remote')
    for n, button in enumerate(buttons, 10):
        check(numbers.get('NAV_' + button.upper()) == n and ("nav%s: [%d]" % (button, n)) in scripts['channel.js'],
              'navigation: the same key on both sides: %s' % button)
    check(numbers.get('HELD_ARROW') == 217 and "heldarrow: [217, 'number']" in scripts['channel.js'] and
          "'heldarrow'" in re.search(r'const KEYS = \[([^\]]+)\]', scripts['link.js'])[1],
          'navigation: a repeated arrow is a key with a short deadline')
    check(not asked - names, 'orders: the page asks for %s, that is no order' % sorted(asked - names))

print('%s: %d failed of %d checks' % ('FAILED' if failed else 'PASSED', failed, checks))
sys.exit(1 if failed else 0)
