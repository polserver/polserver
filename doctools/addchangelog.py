#!/usr/bin/env python3

'''
Inserts the latest CHANGELOG comment of a pull request at the top of core-changes.txt

usage: addchangelog.py <owner>/<repo> <comments file> <MM-DD-YYYY>

The comments file is the output of
  gh api --paginate --slurp repos/<owner>/<repo>/issues/<number>/comments

Only comments of users with write access to the repository count. gh looks that up, so it needs
to be logged in.

Exits with 1 if the CHANGELOG comment is invalid, with 2 if there is none, and with 3 if the
access of its author cannot be looked up.
'''

import json
import os
import re
import subprocess
import sys
import textwrap

TAGS = ('Added', 'Changed', 'Fixed', 'Removed', 'Note', 'Improved')
INDENT = ' ' * 11
NO_COMMENT = 2
LOOKUP_FAILED = 3


def fail(code, message):
    print(message, file=sys.stderr)
    sys.exit(code)


def has_write_access(repo, user):
    # the API reports the maintain role as write, and triage as read
    res = subprocess.run(['gh', 'api', 'repos/{}/collaborators/{}/permission'.format(repo, user),
                          '--jq', '.permission'], capture_output=True, text=True)
    if res.returncode == 0:
        return res.stdout.strip() in ('admin', 'write')
    if 'HTTP 404' in res.stderr:
        return False
    fail(LOOKUP_FAILED, 'Cannot look up the access of {}: {}'.format(user, res.stderr.strip()))


def find_comment(repo, path):
    with open(path, encoding='utf-8') as f:
        pages = json.load(f)
    comments = [c for page in pages for c in page if c['body'].startswith('CHANGELOG')]
    for comment in reversed(comments):
        # the user of a deleted account is null
        if comment['user'] and has_write_access(repo, comment['user']['login']):
            return comment['body']
    return None


def indent_of(line):
    return len(line) - len(line.lstrip())


def parse(comment):
    ''' Returns the author and a list of [tag, first line, [(line, is code), ...]] '''
    lines = comment.strip().expandtabs(4).splitlines()
    m = re.match(r'^CHANGELOG\s+([^:]+?)\s*:?\s*$', lines[0])
    if not m:
        sys.exit('The first line must be: CHANGELOG <author>')
    author = m.group(1)

    entries = []
    fenced = False
    tag_indent = 0
    text_columns = ()
    for line in map(str.rstrip, lines[1:]):
        if line.lstrip().startswith('```'):
            # a fence before the first entry wraps the whole comment
            fenced = not fenced and bool(entries)
            continue
        indent = indent_of(line)
        m = re.match(r'^\s*(\w+)\s*:\s+(.+)$', line)
        if m and m.group(1) in TAGS and indent < len(INDENT) and not fenced:
            entries.append([m.group(1), m.group(2), []])
            tag_indent = indent
            text_columns = (m.start(2), len(INDENT))
            code_start = None
        elif (not fenced and indent <= tag_indent
              and re.match(r'\s*([-*_][-*_ ]*)?[A-Za-z]+[*_ ]*:(?!:|//)', line)):
            sys.exit('Not a valid tag, expected one of {}: {}'.format(', '.join(TAGS),
                                                                    line.strip()))
        elif entries:
            # code is fenced, or indented deeper than the tag without lining up with the text;
            # inside of code, lining up with the text means nothing
            in_code = code_start is not None and indent > code_start
            is_code = fenced or (indent > tag_indent and (in_code or indent not in text_columns))
            if line and not fenced:
                code_start = (code_start if in_code else indent) if is_code else None
            entries[-1][2].append((line, is_code))
        elif line:
            sys.exit('Expected one of {}: {}'.format(', '.join(TAGS), line.strip()))
    if not entries:
        sys.exit('The comment has no entries')
    return author, entries


def split_blocks(first, lines):
    ''' Splits an entry into [kind, lines] blocks of kind 'text', 'code' or 'blank' '''
    blocks = [['text', [first]]]
    for line, is_code in lines:
        if not line:
            kind = 'blank'
        else:
            kind = 'code' if is_code else 'text'
        if blocks[-1][0] != kind:
            blocks.append([kind, []])
        blocks[-1][1].append(line)
    if blocks[-1][0] == 'blank':
        blocks.pop()
    return blocks


def looks_like_tag(line):
    # buildcorechanges.py reads such a line as the start of a new entry
    return re.match(r'\s+[A-Za-z]+\s*:\s', line)


def wrap(text, first_indent):
    is_tag_line = first_indent != INDENT
    for width in range(100, 60, -1):
        lines = textwrap.wrap(text, width, initial_indent=first_indent,
                              subsequent_indent=INDENT, break_long_words=False,
                              break_on_hyphens=False)
        if not any(looks_like_tag(l + ' ') for l in lines[is_tag_line:]):
            return lines
    sys.exit('Cannot wrap without a line starting with "word:": ' + text)


def format_entry(tag, first, lines):
    out = []
    blocks = split_blocks(first, lines)
    code_indent = min([indent_of(l) for kind, ls in blocks if kind == 'code' for l in ls] or [0])
    for kind, block in blocks:
        if kind == 'blank':
            out.append('')
        elif kind == 'text':
            out += wrap(' '.join(map(str.strip, block)), INDENT if out else '{:>9}: '.format(tag))
        else:
            for line in block:
                line = INDENT + line[code_indent:]
                if looks_like_tag(line):
                    sys.exit('Only a tag can be followed by a colon at the start of a line: '
                             + line.strip())
                out.append(line)
    return out


def main():
    repo, commentsfile, date = sys.argv[1:]
    comment = find_comment(repo, commentsfile)
    if comment is None:
        fail(NO_COMMENT, 'No CHANGELOG comment from a user with write access')
    author, entries = parse(comment)

    block = ['{} {}:'.format(date, author)]
    for entry in entries:
        block += format_entry(*entry)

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
