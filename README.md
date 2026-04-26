# QOZ Archiver

A minimal single-file archiver written in C++ using LZW dictionary compression.

## Build

\`\`\`bash
g++ -std=c++17 -O2 -Wall -Wextra -o archiver_qoz archiver_qoz.cpp
\`\`\`

## Usage

\`\`\`bash
./archiver_qoz -c input.txt output.qoz   # compress
./archiver_qoz -x output.qoz restored.txt   # extract
\`\`\`

## Format

Custom .qoz format with LZW compression.
