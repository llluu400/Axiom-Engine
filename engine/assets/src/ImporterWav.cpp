#include "stringra/assets/Importer.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

namespace stringra::assets {

namespace {

std::uint32_t ReadU32LE(const std::uint8_t* data) {
    return static_cast<std::uint32_t>(data[0]) | (static_cast<std::uint32_t>(data[1]) << 8) |
           (static_cast<std::uint32_t>(data[2]) << 16) |
           (static_cast<std::uint32_t>(data[3]) << 24);
}

std::uint16_t ReadU16LE(const std::uint8_t* data) {
    return static_cast<std::uint16_t>(data[0]) |
           static_cast<std::uint16_t>(static_cast<std::uint16_t>(data[1]) << 8);
}

} // namespace

Result<AudioClipAsset> ImportWav(std::string_view absolutePath) {
    const std::string path(absolutePath);
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return MakeError(ErrorCode::NotFound, "audio file does not exist", path);
    }

    std::vector<char> raw((std::istreambuf_iterator<char>(file)),
                          std::istreambuf_iterator<char>());
    std::vector<std::uint8_t> bytes(raw.begin(), raw.end());
    if (bytes.size() < 44) {
        return MakeError(ErrorCode::ParseError, "WAV file too small", path);
    }
    if (std::memcmp(bytes.data(), "RIFF", 4) != 0 ||
        std::memcmp(bytes.data() + 8, "WAVE", 4) != 0) {
        return MakeError(ErrorCode::ParseError, "not a RIFF/WAVE file", path);
    }

    AudioClipAsset clip;
    clip.sourcePath = path;

    bool          haveFormat = false;
    std::uint32_t dataBytes  = 0;
    std::size_t   offset     = 12;

    while (offset + 8 <= bytes.size()) {
        const std::uint8_t* chunk = bytes.data() + offset;
        const std::uint32_t size = ReadU32LE(chunk + 4);
        const std::size_t   body = offset + 8;
        if (body + size > bytes.size()) {
            // 截断的 chunk：尽力读取已有部分（data chunk 常见）。
            if (std::memcmp(chunk, "data", 4) == 0) {
                dataBytes = static_cast<std::uint32_t>(bytes.size() - body);
            }
            break;
        }

        if (std::memcmp(chunk, "fmt ", 4) == 0 && size >= 16) {
            const std::uint16_t audioFormat   = ReadU16LE(chunk + 8);
            const std::uint16_t channels      = ReadU16LE(chunk + 10);
            const std::uint32_t sampleRate    = ReadU32LE(chunk + 12);
            const std::uint32_t blockAlign    = ReadU16LE(chunk + 20);
            const std::uint16_t bitsPerSample = ReadU16LE(chunk + 22);

            // 1 = PCM；0xFFFE（extensible）按 PCM 处理，其余（ADPCM 等）暂不支持。
            if (audioFormat != 1 && audioFormat != 0xFFFE) {
                return MakeError(ErrorCode::Unsupported,
                                 "unsupported WAV encoding (format=" +
                                     std::to_string(audioFormat) + ")",
                                 path);
            }
            if (channels == 0 || channels > 8) {
                return MakeError(ErrorCode::ParseError, "invalid WAV channel count", path);
            }
            if (sampleRate == 0) {
                return MakeError(ErrorCode::ParseError, "invalid WAV sample rate", path);
            }
            if (blockAlign == 0) {
                return MakeError(ErrorCode::ParseError, "invalid WAV block align", path);
            }
            if (bitsPerSample != 8 && bitsPerSample != 16 && bitsPerSample != 24 &&
                bitsPerSample != 32) {
                return MakeError(ErrorCode::Unsupported,
                                 "unsupported WAV bit depth: " +
                                     std::to_string(bitsPerSample),
                                 path);
            }
            clip.sampleRate    = sampleRate;
            clip.channels      = channels;
            clip.bitsPerSample = bitsPerSample;
            haveFormat         = true;
        } else if (std::memcmp(chunk, "data", 4) == 0) {
            dataBytes = size;
        }

        offset = body + size + (size & 1u);  // chunk 按 2 字节对齐
    }

    if (!haveFormat) {
        return MakeError(ErrorCode::ParseError, "WAV missing fmt chunk", path);
    }
    if (dataBytes == 0) {
        return MakeError(ErrorCode::ParseError, "WAV has no audio data", path);
    }

    const std::uint32_t blockAlign =
        clip.channels * (clip.bitsPerSample / 8u);
    clip.frameCount      = dataBytes / blockAlign;
    clip.durationSeconds = static_cast<double>(clip.frameCount) /
                           static_cast<double>(clip.sampleRate);
    if (clip.frameCount == 0) {
        return MakeError(ErrorCode::ParseError, "WAV has zero frames", path);
    }
    return clip;
}

} // namespace stringra::assets
