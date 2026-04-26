// archiver_lzw.cpp - A single-file archiver using LZW dictionary compression
// ============================================================================
// ARCHIVE FILE FORMAT (version 2 - LZW)
// ============================================================================


#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <unordered_map>
#include <cstdint>
#include <cstring>
#include <filesystem>

namespace fs = std::filesystem;

static const char    MAGIC[4]      = {'Q', 'O', 'Z', '1'};
static const uint8_t VERSION       = 0x02;
static const uint32_t MAX_DICT_SIZE = 65536;   

// ---------------------------------------------------------------------------
// Little-endian I/O helpers (same idea as the simple version - portable
// integer storage independent of the host CPU's byte order).
// ---------------------------------------------------------------------------
static void writeLE16(std::ostream& out, uint16_t v) {
    out.put(static_cast<char>( v        & 0xFF));
    out.put(static_cast<char>((v >> 8)  & 0xFF));
}
static void writeLE64(std::ostream& out, uint64_t v) {
    for (int i = 0; i < 8; ++i)
        out.put(static_cast<char>((v >> (i * 8)) & 0xFF));
}
static uint16_t readLE16(std::istream& in) {
    uint8_t b0 = static_cast<uint8_t>(in.get());
    uint8_t b1 = static_cast<uint8_t>(in.get());
    return static_cast<uint16_t>(b0) | (static_cast<uint16_t>(b1) << 8);
}
static uint64_t readLE64(std::istream& in) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) {
        uint8_t b = static_cast<uint8_t>(in.get());
        v |= static_cast<uint64_t>(b) << (i * 8);
    }
    return v;
}

// ---------------------------------------------------------------------------
// lzwEncode(): read all bytes from 'data', return a vector of dictionary codes.
// ---------------------------------------------------------------------------
static std::vector<uint16_t> lzwEncode(const std::vector<uint8_t>& data) {
    std::vector<uint16_t> output;
    if (data.empty()) return output;

    // Initialize dictionary with all 256 single-byte sequences.
    std::unordered_map<std::string, uint16_t> dict;
    dict.reserve(MAX_DICT_SIZE);
    for (uint32_t i = 0; i < 256; ++i) {
        dict[std::string(1, static_cast<char>(i))] = static_cast<uint16_t>(i);
    }
    uint32_t nextCode = 256;   

    std::string w;             // the current matched prefix
    w.reserve(64);
    for (uint8_t c : data) {
        std::string wc = w;
        wc.push_back(static_cast<char>(c));

        if (dict.find(wc) != dict.end()) {
            w = std::move(wc);
        } else {
            output.push_back(dict[w]);
            if (nextCode < MAX_DICT_SIZE) {
                dict[wc] = static_cast<uint16_t>(nextCode++);
            }
            w = std::string(1, static_cast<char>(c));
        }
    }
    if (!w.empty()) {
        output.push_back(dict[w]);
    }
    return output;
}

static std::vector<uint8_t> lzwDecode(const std::vector<uint16_t>& codes) {
    std::vector<uint8_t> output;
    if (codes.empty()) return output;

    std::vector<std::string> dict(256);
    for (uint32_t i = 0; i < 256; ++i) {
        dict[i] = std::string(1, static_cast<char>(i));
    }

    std::string prev = dict[codes[0]];
    for (uint8_t b : prev) output.push_back(b);

    for (size_t i = 1; i < codes.size(); ++i) {
        uint16_t code = codes[i];
        std::string entry;

        if (code < dict.size()) {
            
            entry = dict[code];
        } else if (code == dict.size()) {
            entry = prev + prev[0];
        } else {
            throw std::runtime_error("Corrupt archive: invalid LZW code.");
        }

        // Emit the decoded bytes.
        for (uint8_t b : entry) output.push_back(b);

        if (dict.size() < MAX_DICT_SIZE) {
            dict.push_back(prev + entry[0]);
        }
        prev = std::move(entry);
    }
    return output;
}

static std::vector<uint8_t> readAllBytes(const std::string& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) throw std::runtime_error("Cannot open input file: " + path);
    std::streamsize size = in.tellg();
    in.seekg(0, std::ios::beg);
    std::vector<uint8_t> buf(static_cast<size_t>(size));
    if (size > 0 && !in.read(reinterpret_cast<char*>(buf.data()), size)) {
        throw std::runtime_error("Failed to read file: " + path);
    }
    return buf;
}

static void archive(const std::string& inputPath, const std::string& outputPath) {
    if (!fs::exists(inputPath))
        throw std::runtime_error("Input file not found: " + inputPath);

    std::vector<uint8_t> data = readAllBytes(inputPath);
    const uint64_t originalSize = data.size();

    std::string filename = fs::path(inputPath).filename().string();
    if (filename.size() > 0xFFFF)
        throw std::runtime_error("Filename too long.");

    std::vector<uint16_t> codes = lzwEncode(data);

    std::ofstream out(outputPath, std::ios::binary);
    if (!out) throw std::runtime_error("Cannot create output file: " + outputPath);

    // --- Header ---
    out.write(MAGIC, 4);
    out.put(static_cast<char>(VERSION));
    writeLE16(out, static_cast<uint16_t>(filename.size()));
    out.write(filename.data(), filename.size());
    writeLE64(out, originalSize);
    writeLE64(out, static_cast<uint64_t>(codes.size()));

    // --- Payload: each code as 2 little-endian bytes ---
    for (uint16_t code : codes) writeLE16(out, code);
    out.flush();

    const uint64_t archivedSize = fs::file_size(outputPath);
    std::cout << "Archived '" << inputPath << "' -> '" << outputPath << "'\n"
              << "  Original size:  " << originalSize  << " bytes\n"
              << "  Archive size:   " << archivedSize  << " bytes\n"
              << "  LZW codes:      " << codes.size()  << "\n";
    if (originalSize > 0) {
        double ratio = (1.0 - static_cast<double>(archivedSize) / originalSize) * 100.0;
        std::cout << "  Space savings:  " << ratio << "%\n";
    }
}

static void extract(const std::string& inputPath, const std::string& outputPath) {
    std::ifstream in(inputPath, std::ios::binary);
    if (!in) throw std::runtime_error("Cannot open archive: " + inputPath);

    char magic[4];
    in.read(magic, 4);
    if (in.gcount() != 4 || std::memcmp(magic, MAGIC, 4) != 0)
        throw std::runtime_error("Invalid archive: bad magic number.");

    uint8_t version = static_cast<uint8_t>(in.get());
    if (version != VERSION)
        throw std::runtime_error("Unsupported archive version: " + std::to_string(version));

    uint16_t nameLen = readLE16(in);
    std::string origName(nameLen, '\0');
    in.read(&origName[0], nameLen);
    if (in.gcount() != static_cast<std::streamsize>(nameLen))
        throw std::runtime_error("Invalid archive: truncated filename.");

    uint64_t originalSize = readLE64(in);
    uint64_t numCodes     = readLE64(in);

    std::vector<uint16_t> codes;
    codes.reserve(static_cast<size_t>(numCodes));
    for (uint64_t i = 0; i < numCodes; ++i) {
        codes.push_back(readLE16(in));
        if (!in) throw std::runtime_error("Invalid archive: truncated payload.");
    }

    std::vector<uint8_t> data = lzwDecode(codes);
    if (data.size() != originalSize) {
        throw std::runtime_error("Decoded size doesn't match header. Archive may be corrupt.");
    }

    std::ofstream out(outputPath, std::ios::binary);
    if (!out) throw std::runtime_error("Cannot create output file: " + outputPath);
    if (!data.empty())
        out.write(reinterpret_cast<const char*>(data.data()), data.size());
    out.flush();

    std::cout << "Extracted '" << inputPath << "' -> '" << outputPath << "'\n"
              << "  Original filename in archive: " << origName << "\n"
              << "  Restored size: " << originalSize << " bytes\n";
}

static void printUsage(const char* prog) {
    std::cerr
        << "Usage:\n"
        << "  " << prog << " -c <input>      <output.qoz>   Archive a file (LZW)\n"
        << "  " << prog << " -x <input.qoz>  <output>       Extract a file\n";
}

int main(int argc, char* argv[]) {
    if (argc != 4) { printUsage(argv[0]); return 1; }

    std::string mode = argv[1], input = argv[2], output = argv[3];
    try {
        if      (mode == "-c") archive(input, output);
        else if (mode == "-x") extract(input, output);
        else { std::cerr << "Unknown mode: " << mode << "\n"; printUsage(argv[0]); return 1; }
    } catch (const std::exception& e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 2;
    }
    return 0;
}
