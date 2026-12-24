# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The files of the page for a phone, read and not run: its texts are whole in every language, the page asks for no text
# that there is not, and nothing in it would be refused by its own policy, makes a page out of a text, or goes anywhere
# else. usage: page_check.py <page folder>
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
scripts = {f: read(f) for f in files if f.endswith('.js') and f != 'noble.js' and not f.startswith('noble-')}
check(len(scripts) >= 10, 'files: the scripts of the page')

# ---- the languages
index = json.loads(read('lang/index.json'))
have = {f[:-5] for f in os.listdir(os.path.join(root, 'lang'))} - {'index'}
check([l['code'] for l in index][:1] == ['en_gb'], 'languages: English first: it is what is left when nothing else fits')
check({l['code'] for l in index} == have and len(index) == len(have), 'languages: the list and the files: %s' %
      sorted({l['code'] for l in index} ^ have))
also = [a for l in index for a in l.get('also', [])]
check(len(also) == len(set(also)) and all(re.fullmatch('[a-z]{2,3}-([a-z]{2}|[0-9]{3})', a) for a in also), 'languages: who else reads one')
for l in index:
    check(re.fullmatch(r'[a-z]{2,3}_[a-z]{2}(@[a-z]+)?', l['code']) and l['name'].strip() == l['name'] != '' and
          l.get('rtl', True) is True and set(l) <= {'code', 'name', 'also', 'rtl'}, 'languages: %s' % l)
english = json.loads(read('lang/en_gb.json'), object_pairs_hook=once)
marks = lambda text: sorted(set(re.findall(r'\{\w+\}', text)))
for code in sorted(have):
    texts = json.loads(read('lang/%s.json' % code), object_pairs_hook=once)
    check(list(texts) == list(english), 'texts: %s has not the texts of English, in their order: %s' %
          (code, sorted(set(texts) ^ set(english))))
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
    check(key in named or key.startswith('level.'), 'texts: nobody asks for %s' % key)
for level in ('guest', 'remote', 'picture', 'administer'):
    check('level.' + level in english, 'texts: the permission ' + level)

# ---- what its own policy would refuse, what makes a page of a text, and what goes elsewhere
html = read('index.html')
check(not re.search(r'<style|<script(?![^>]*\ssrc=)|\sstyle=|\son\w+=|javascript:', html), 'policy: something inline in index.html')
for name, text in scripts.items():
    bare = re.sub(r'(?m)^\s*//.*$', '', text)
    for bad in ('innerHTML', 'outerHTML', 'insertAdjacentHTML', 'document.write', 'eval(', 'new Function', 'srcdoc', "'style'", '"style"',
                'DOMParser', 'createContextualFragment', 'console.'):
        check(bad not in bare, 'policy: %s in %s' % (bad, name))
    for address in re.findall(r"https?://[^'\"\s`]+", bare):
        check(address == 'http://www.w3.org/2000/svg', 'elsewhere: %s in %s' % (address, name))
    for file in re.findall(r"from '([^']+)'|import\('([^']+)'\)", bare):
        file = file[0] or file[1]
        check(file.startswith('./') and (file[2:] in files or file[2:] == 'noble.js'), 'files: %s asks for %s' % (name, file))
    check('\r' not in text and all(len(line) <= 150 for line in text.split('\n')), 'files: the lines of %s' % name)
for name in ('index.html', 'page.css', 'mark.svg'):
    for address in re.findall(r"(?:https?:)?//[^'\"\s)]+", re.sub(r'<!--.*?-->|/\*.*?\*/', '', read(name), flags=re.S)):
        check(address == 'http://www.w3.org/2000/svg', 'elsewhere: %s in %s' % (address, name))
for file in re.findall(r'(?:src|href)="/([^"]+)"', html) + re.findall(r'url\(/([^)]+)\)', read('page.css')):
    check(file in files or file == 'jost.ttf', 'files: the page asks for %s' % file)
for name in files:
    check(name == 'lang' or re.fullmatch(r'[a-z0-9_@.-]+\.(html|css|js|svg|json|ttf|md|txt)', name), 'files: the porter does not give %s' % name)

# ---- left and right belong to the start and the end of a line, but in what does not turn with it
css = re.sub(r'/\*.*?\*/', '', read('page.css'), flags=re.S)
TURNS_NOT = r'\.(ecl|huge|track|bead|tip|trans|hub|sun|volk|vols|ring|bar|disc)\b|\.dark \.btn|\.bare|#say|\.lost|\.hero:after|@|:root'
for rule in re.findall(r'([^{}]+)\{([^{}]*)\}', css):
    if re.search(r'(^|;|\s)(left|right|margin-left|margin-right|padding-left|padding-right|text-align:(left|right))\s*:', rule[1]) or \
            re.search(r'text-align:(left|right)', rule[1]):
        check(re.search(TURNS_NOT, rule[0]), 'sides: %s does not turn with the language' % rule[0].strip())

print('%s: %d failed of %d checks' % ('FAILED' if failed else 'PASSED', failed, checks))
sys.exit(1 if failed else 0)
