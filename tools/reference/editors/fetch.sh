#!/bin/sh
# Fetch the editor sources this assessment was based on.
#
# nano is ALREADY VENDORED in ../nano -- the build needs nothing from
# here. This is for UPDATING it to a newer release, and for vim, whose
# 17MB tree genuinely is too large to carry for something nothing
# compiles.
#
# To update nano: run this, then copy src/*.c src/*.h and COPYING over
# ../nano/. The port modifies no nano source, so an update is a copy
# rather than a merge.
set -e
mkdir -p "$(dirname "$0")/src" && cd "$(dirname "$0")/src"
curl -L -o vim.tgz  https://codeload.github.com/vim/vim/tar.gz/refs/tags/v9.1.0000
curl -L -o nano.tgz https://codeload.github.com/madnight/nano/tar.gz/refs/heads/master
tar -xzf vim.tgz && tar -xzf nano.tgz
echo "Sources in $(pwd). See ../ASSESSMENT.md before starting."
