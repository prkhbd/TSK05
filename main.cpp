#include <iostream>
#include <fstream>
#include <vector>
#include <unordered_map>
#include <algorithm>
#include <cstdint>
#include <string>
#include <stdexcept>

using namespace std;

const int ALPH = 256;

struct BitWriter {
    ofstream& out;
    uint64_t buffer = 0;
    int bits = 0;

    BitWriter(ofstream& stream) : out(stream) {}

    void write(uint32_t value, int length) {
        buffer |= (uint64_t)value << bits;
        bits += length;

        while (bits >= 8) {
            out.put((char)(buffer & 255));
            buffer >>= 8;
            bits -= 8;
        }
    }

    void flush() {
        if (bits > 0) {
            out.put((char)(buffer & 255));
        }
    }
};

struct BitReader {
    ifstream& in;
    uint64_t buffer = 0;
    int bits = 0;

    BitReader(ifstream& stream) : in(stream) {}

    bool read(uint32_t& value, int length) {
        while (bits < length) {

            int byte = in.get();

            if (byte == EOF) {
                return false;
            }

            buffer |= (uint64_t)byte << bits;
            bits += 8;
        }

        value = buffer & ((1u << length) - 1);

        buffer >>= length;
        bits -= length;

        return true;
    }
};

void resetEncoderDictionary(
    vector<unordered_map<unsigned char, int>>& transitions,
    int& dictionarySize
) {
    transitions.clear();
    transitions.resize(ALPH);

    dictionarySize = ALPH;
}

void resetDecoderDictionary(
    vector<int>& parent,
    vector<unsigned char>& symbol,
    int& dictionarySize
) {
    for (int i = 0; i < ALPH; ++i) {
        parent[i] = -1;
        symbol[i] = (unsigned char)i;
    }

    dictionarySize = ALPH;
}

void compressFile(
    const string& inputFile,
    const string& outputFile,
    int maxBits,
    int resetMode
) {
    ifstream in(inputFile, ios::binary);
    ofstream out(outputFile, ios::binary);

    if (!in) {
        throw runtime_error("Cannot open input file");
    }

    if (!out) {
        throw runtime_error("Cannot open output file");
    }

    if (maxBits < 8 || maxBits > 16) {
        throw runtime_error("maxBits must be in range [8, 16]");
    }

    out.put('L');
    out.put('Z');
    out.put('W');

    out.put((uint8_t)maxBits);
    out.put((uint8_t)resetMode);

    in.seekg(0, ios::end);

    uint64_t originalSize = in.tellg();

    in.seekg(0, ios::beg);

    out.write(
        reinterpret_cast<char*>(&originalSize),
        sizeof(originalSize)
    );

    vector<unordered_map<unsigned char, int>> transitions;

    int dictionarySize;

    resetEncoderDictionary(transitions, dictionarySize);

    int maxDictionarySize = 1u << maxBits;
    int currentBitLength = 8;

    BitWriter writer(out);

    int currentState = -1;

    char character;

    while (in.get(character)) {

        unsigned char currentChar = (unsigned char)character;

        if (currentState == -1) {
            currentState = currentChar;
            continue;
        }

        auto iterator = transitions[currentState].find(currentChar);

        if (iterator != transitions[currentState].end()) {

            currentState = iterator->second;

        } else {

            writer.write(currentState, currentBitLength);

            if (dictionarySize < maxDictionarySize) {

                transitions[currentState][currentChar] = dictionarySize;

                transitions.emplace_back();

                ++dictionarySize;

                if (
                    dictionarySize == (1u << currentBitLength) &&
                    currentBitLength < maxBits
                ) {
                    ++currentBitLength;
                }

            } else if (resetMode) {

                resetEncoderDictionary(
                    transitions,
                    dictionarySize
                );

                currentBitLength = 8;

                currentState = currentChar;

                continue;
            }

            currentState = currentChar;
        }
    }

    if (currentState != -1) {
        writer.write(currentState, currentBitLength);
    }

    writer.flush();
}

void decompressFile(
    const string& inputFile,
    const string& outputFile
) {
    ifstream in(inputFile, ios::binary);
    ofstream out(outputFile, ios::binary);

    if (!in) {
        throw runtime_error("Cannot open input file");
    }

    if (!out) {
        throw runtime_error("Cannot open output file");
    }

    if (
        in.get() != 'L' ||
        in.get() != 'Z' ||
        in.get() != 'W'
    ) {
        throw runtime_error("Invalid file header");
    }

    int maxBits = (uint8_t)in.get();
    int resetMode = (uint8_t)in.get();

    uint64_t originalSize;

    in.read(
        reinterpret_cast<char*>(&originalSize),
        sizeof(originalSize)
    );

    if (maxBits < 8 || maxBits > 16) {
        throw runtime_error("Invalid maxBits value");
    }

    int maxDictionarySize = 1u << maxBits;
    int currentBitLength = 8;

    vector<int> parent(maxDictionarySize);
    vector<unsigned char> symbol(maxDictionarySize);

    int dictionarySize;

    resetDecoderDictionary(
        parent,
        symbol,
        dictionarySize
    );

    BitReader reader(in);

    uint32_t currentCode;

    if (!reader.read(currentCode, currentBitLength)) {
        throw runtime_error("Unexpected end of file");
    }

    vector<unsigned char> previousString;

    int current = currentCode;

    while (current != -1) {
        previousString.push_back(symbol[current]);
        current = parent[current];
    }

    reverse(
        previousString.begin(),
        previousString.end()
    );

    if (previousString.empty()) {
        throw runtime_error("Invalid initial code");
    }

    out.write(
        (char*)previousString.data(),
        previousString.size()
    );

    uint64_t writtenBytes = previousString.size();

    int previousCode = currentCode;

    while (writtenBytes < originalSize) {

        if (!reader.read(currentCode, currentBitLength)) {
            break;
        }

        vector<unsigned char> currentString;

        int code = currentCode;

        if (code < dictionarySize) {

            while (code != -1) {
                currentString.push_back(symbol[code]);
                code = parent[code];
            }

            reverse(
                currentString.begin(),
                currentString.end()
            );

        } else if (code == dictionarySize) {

            currentString = previousString;
            currentString.push_back(previousString[0]);

        } else {

            throw runtime_error("Corrupted compressed stream");
        }

        if (currentString.empty()) {
            throw runtime_error("Decoding error");
        }

        out.write(
            (char*)currentString.data(),
            currentString.size()
        );

        writtenBytes += currentString.size();

        if (dictionarySize >= maxDictionarySize) {

            if (resetMode) {

                resetDecoderDictionary(
                    parent,
                    symbol,
                    dictionarySize
                );

                currentBitLength = 8;

                previousCode = -1;
            }

        } else {

            if (previousCode != -1) {

                parent[dictionarySize] = previousCode;
                symbol[dictionarySize] = currentString[0];

                ++dictionarySize;

                if (
                    dictionarySize == (1u << currentBitLength) &&
                    currentBitLength < maxBits
                ) {
                    ++currentBitLength;
                }
            }
        }

        previousString.swap(currentString);

        previousCode = currentCode;
    }
}

int main(int argc, char* argv[]) {
    ios::sync_with_stdio(false);
    cin.tie(nullptr);

    try {

        if (argc < 2) {
            throw runtime_error("No mode specified");
        }

        string mode = argv[1];

        if (mode == "-c") {

            if (argc != 6) {
                throw runtime_error(
                    "Usage: -c input output maxBits resetMode"
                );
            }

            compressFile(
                argv[2],
                argv[3],
                stoi(argv[4]),
                stoi(argv[5])
            );

        } else if (mode == "-d") {

            if (argc != 4) {
                throw runtime_error(
                    "Usage: -d input output"
                );
            }

            decompressFile(
                argv[2],
                argv[3]
            );

        } else {

            throw runtime_error("Unknown mode");
        }

    } catch (const exception& exceptionObject) {

        cerr << exceptionObject.what() << '\n';

        return 1;
    }

    return 0;
}