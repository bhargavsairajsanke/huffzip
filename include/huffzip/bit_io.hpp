#pragma once
#include <cstddef>
#include <cstdint>
#include <istream>
#include <ostream>
#include <stdexcept>
#include <vector>

namespace hz {

// Packs variable-length codes into bytes, most significant bit first.
class BitWriter {
public:
    explicit BitWriter(std::ostream& out) : out_(out) { buf_.reserve(kFlushAt); }

    // Write the low `len` bits of `code`, MSB first.
    void write(uint64_t code, int len) {
        for (int i = len - 1; i >= 0; --i) {
            cur_ = static_cast<uint8_t>((cur_ << 1) | ((code >> i) & 1u));
            if (++filled_ == 8) pushByte();
        }
    }

    // Pad the final byte with zero bits and flush everything.
    void finish() {
        if (filled_ > 0) {
            cur_ = static_cast<uint8_t>(cur_ << (8 - filled_));
            pushByte();
        }
        flush();
    }

private:
    static constexpr size_t kFlushAt = 1 << 16;

    void pushByte() {
        buf_.push_back(cur_);
        cur_ = 0;
        filled_ = 0;
        if (buf_.size() >= kFlushAt) flush();
    }
    void flush() {
        out_.write(reinterpret_cast<const char*>(buf_.data()),
                   static_cast<std::streamsize>(buf_.size()));
        buf_.clear();
    }

    std::ostream& out_;
    std::vector<uint8_t> buf_;
    uint8_t cur_ = 0;
    int filled_ = 0;
};

// Reads bits back in the same order, refilling from the stream in 64 KiB chunks.
class BitReader {
public:
    explicit BitReader(std::istream& in) : in_(in), buf_(1 << 16) {}

    int readBit() {
        if (left_ == 0) {
            if (pos_ == size_ && !refill())
                throw std::runtime_error("unexpected end of compressed data");
            cur_ = buf_[pos_++];
            left_ = 8;
        }
        --left_;
        return (cur_ >> left_) & 1;
    }

private:
    bool refill() {
        in_.read(reinterpret_cast<char*>(buf_.data()),
                 static_cast<std::streamsize>(buf_.size()));
        size_ = static_cast<size_t>(in_.gcount());
        pos_ = 0;
        return size_ > 0;
    }

    std::istream& in_;
    std::vector<uint8_t> buf_;
    size_t pos_ = 0, size_ = 0;
    uint8_t cur_ = 0;
    int left_ = 0;
};

}  // namespace hz
