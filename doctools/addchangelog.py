#!/usr/bin/env python3

'''
Inserts the latest CHANGELOG comment of a pull request at the top of core-changes.txt

usage: addchangelog.py <comments file> <MM-DD-YYYY>

The comments file is the output of
  gh api --paginate --slurp repos/<owner>/<repo>/issues/<number>/comments

Exits with 2 if there is no CHANGELOG comment, and with 1 if it is invalid.
'''

import json
import os
import re
import sys
import textwrap

TAGS = ('Added', 'Changed', 'Fixed', 'Removed', 'Note', 'Improved')
INDENT = ' ' * 11
MAINTAINERS = ('OWNER', 'MEMBER', 'COLLABORATOR')
NO_COMMENT = 2


def find_comment(path):
    with open(path, encoding='utf-8') as f:
        pages = json.load(f)
    found = [c['body'] for page in pages for c in page
             if c['body'].startswith('CHANGELOG') and c['author_association'] in MAINTAINERS]
    return found[-1] if found else None


def parse(comment):
    lines = comment.strip().splitlines()
    m = re.match(r'^CHANGELOG\s+([^:]+?)\s*:?\s*$', lines[0])
    if not m:
        sys.exit('The first line must be: CHANGELOG <author>')
    author = m.group(1)

    entries = []
    for line in map(str.strip, lines[1:]):
        if not line or line.startswith('```'):
            continue
        m = re.match(r'^(\w+)\s*:\s+(.+)$', line)
        if m and m.group(1) in TAGS:
            entries.append([m.group(1), m.group(2)])
        elif entries:
            entries[-1][1] += ' ' + line
        else:
            sys.exit('Expected one of {}: {}'.format(', '.join(TAGS), line))
    if not entries:
        sys.exit('The comment has no entries')
    return author, entries


def wrap(tag, text):
    # buildcorechanges.py reads a wrapped line starting with "word: " as a new tag
    for width in range(100, 60, -1):
        lines = textwrap.wrap(text, width, initial_indent='{:>9}: '.format(tag),
                              subsequent_indent=INDENT, break_long_words=False,
                              break_on_hyphens=False)
        if not any(re.match(r'\s+[A-Za-z]+\s*:\s', l + ' ') for l in lines[1:]):
            return lines
    sys.exit('Cannot wrap without a line starting with "word:": ' + text)


def main():
    commentsfile, date = sys.argv[1:]
    comment = find_comment(commentsfile)
    if comment is None:
        print('No CHANGELOG comment from a maintainer', file=sys.stderr)
        sys.exit(NO_COMMENT)
    author, entries = parse(comment)

    block = ['{} {}:'.format(date, author)]
    for tag, text in entries:
        block += wrap(tag, text)

    path = os.path.join(os.path.dirname(os.path.realpath(__file__)),
                        '..', 'pol-core', 'doc', 'core-changes.txt')
    with open(path, encoding='utf-8') as f:
        version, rest = f.read().split('\n', 1)
    if not version.startswith('-- POL'):
        sys.exit('core-changes.txt does not start with a version line')
    with open(path, 'w', encoding='utf-8') as f:
        f.write('\n'.join([version] + block) + '\n' + rest)


if __name__ == '__main__':
    main()
