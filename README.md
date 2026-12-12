# huffzip: LZ77 + Huffman file compressor (C++17)

A command-line tool that compresses and restores single files without loss.

## Build and run
Needs a C++17 compiler. On Linux or macOS:

    g++ -std=c++17 -O2 -Iinclude src/lz77.cpp src/huffman.cpp src/codec.cpp src/main.cpp -o huffzip
    ./huffzip compress notes.txt
    ./huffzip decompress notes.txt.hz restored.txt

Without an output name, decompress writes to the original name and overwrites that file.

## Tests
    cmake -B build
    cmake --build build
    ctest --test-dir build

## Project layout
    include/huffzip/  headers
    src/              LZ77, Huffman, file format, command line
    tests/            round-trip tests

## How it works
    compress:   file -> 1 MiB block -> LZ77 -> Huffman -> .hz
    decompress: .hz  -> Huffman decode -> LZ77 decode -> original block

1. LZ77 (src/lz77.cpp) replaces repeated text with "go back D bytes, copy L bytes".
   "abcdabcdabc" becomes: a b c d (distance 4, length 7).
   A hash of the next 4 bytes finds earlier candidates; up to 128 are checked.
2. Huffman (src/huffman.cpp) then gives frequent bytes of that LZ77 output shorter codes.
3. src/codec.cpp runs the two stages and writes the file.

## File format (version 2, little-endian)
File: "HZIP" | version=2 (1 byte) | original size (8) | blocks

Block: type (1) | raw size (4), then
- type 0 (stored): the raw bytes
- type 1 (packed): token size (4) | payload size (4) | 256 code lengths | Huffman bits

Version 1 files (Huffman only) can still be decompressed.

## Measured (9.8 MB of Python source, -O2, one run)
| Tool | Output bytes | Ratio |
|---|---|---|
| Huffman only | 5,791,315 | 59.1% |
| LZ77 + Huffman | 2,417,898 | 24.7% |
| gzip -6 | 2,229,705 | 22.7% |

## Limitations
- One file at a time, no folders.
- No checksum, so some damaged files can decompress to wrong data without an error.
- This is not the .zip or DEFLATE format; only huffzip can open .hz files.
- Matches do not cross 1 MiB block boundaries.

