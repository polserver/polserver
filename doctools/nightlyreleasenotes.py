#!/usr/bin/env python3

'''
This script fetches the release notes from GitHub for the NightlyRelease, and
sorts release notes into "Notable Commits" (for commits that touched
core-changes.txt) and "Additional Commits" (for those that did not).

The entry of a CHANGELOG pull request comment is committed separately, as
"Changelog for #<pull request>". Such a commit makes its pull request notable and
is not listed itself.
'''

import json
import os
import re
import subprocess
import sys
import urllib.request

COMMIT_URL_REGEX = re.compile('https://github.com/polserver/polserver/commit/([0-9a-f]{40})')
PULL_URL_REGEX = re.compile('https://github.com/polserver/polserver/pull/([0-9]+)')
CHANGELOG_COMMIT_REGEX = re.compile('^([0-9a-f]{40}) Changelog for #([0-9]+)$')
NIGHTLY_RELEASE_URL = 'https://api.github.com/repos/polserver/polserver/releases/tags/NightlyRelease'

class GitBlame:
      def __init__(self, path):
            process = subprocess.Popen(['git', 'blame', '-l', '--', path], stdout=subprocess.PIPE, text=True)

            self.commits = set()

            for line in process.stdout:
                commit = line[0:line.index(' ')]
                self.commits.add(commit)

            process.wait()

class ChangelogCommits:
      def __init__(self, path):
            log = subprocess.run(['git', 'log', '--format=%H %s', '--', path],
                                 stdout=subprocess.PIPE, text=True, check=True).stdout

            self.commits = set()
            self.pulls = set()

            for line in log.splitlines():
                matches = CHANGELOG_COMMIT_REGEX.match(line)
                if matches:
                    self.commits.add(matches[1])
                    self.pulls.add(matches[2])

class Main:
    def run(self):

        mydir = os.path.dirname(os.path.realpath(__file__))

        try:
            path = os.path.join(mydir,'..','pol-core','doc','core-changes.txt')
            changes = GitBlame(path)
            changelogs = ChangelogCommits(path)

            request = urllib.request.Request(NIGHTLY_RELEASE_URL)
            request.add_header('Accept', 'application/vnd.github+json')

            notable_commits = []
            additional_commits = []

            with urllib.request.urlopen(request) as response:
                url_content = response.read().decode('utf-8')
                json_data = json.loads(url_content)
                body = json_data['body']

                for line in body.splitlines():
                    matches = COMMIT_URL_REGEX.search(line)
                    if matches:
                        commit_id = matches[1]
                        pull = PULL_URL_REGEX.search(line)
                        if commit_id in changelogs.commits:
                            continue
                        if commit_id in changes.commits or (pull and pull[1] in changelogs.pulls):
                            notable_commits.append(line)
                        else:
                            additional_commits.append(line)

            print('## Notable Commits')
            for line in notable_commits:
                print(line)
            print('## Additional Commits')
            for line in additional_commits:
                print(line)

        except subprocess.CalledProcessError as e:
            print(f"Error: Command '{e.cmd}' failed with return code {e.returncode}.")
        except urllib.error.URLError as e:
            print(f'Error: Unable to fetch URL. {e}')
            sys.exit(1)
        except Exception as e:
            print(f'Error: {e}')
            sys.exit(1)


if __name__ == '__main__':
    Main().run()
