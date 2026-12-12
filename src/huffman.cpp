#include "huffzip/huffman.hpp"

#include <algorithm>
#include <queue>
#include <stdexcept>
#include <utility>

namespace hz {
namespace {

struct Node {
    uint64_t freq;
    int left;    // index into the pool, -1 for a leaf
    int right;
    int sym;     // byte value for a leaf, -1 for an internal node
};

// Symbols with a non-zero length, ordered by (length, symbol value).
// This ordering IS the canonical Huffman convention.
std::vector<int> canonicalOrder(const LengthTable& lens) {
    std::vector<int> syms;
    for (int s = 0; s < kAlphabet; ++s)
        if (lens[s] > 0) syms.push_back(s);
    std::sort(syms.begin(), syms.end(), [&](int a, int b) {
        return lens[a] != lens[b] ? lens[a] < lens[b] : a < b;
    });
    return syms;
}

}  // namespace

LengthTable buildCodeLengths(const FreqTable& freq) {
    LengthTable lens{};
    std::vector<Node> pool;
    pool.reserve(2 * kAlphabet);

    // Min-heap of pool indices: smallest frequency first, ties broken by index
    // so that the output is deterministic on every platform.
    auto cmp = [&pool](int a, int b) {
        if (pool[a].freq != pool[b].freq) return pool[a].freq > pool[b].freq;
        return a > b;
    };
    std::priority_queue<int, std::vector<int>, decltype(cmp)> pq(cmp);

    for (int s = 0; s < kAlphabet; ++s) {
        if (freq[s] == 0) continue;
        pool.push_back({freq[s], -1, -1, s});
        pq.push(static_cast<int>(pool.size()) - 1);
    }
    if (pool.empty()) return lens;                         // empty input
    if (pool.size() == 1) { lens[pool[0].sym] = 1; return lens; }  // one symbol

    while (pq.size() > 1) {
        int a = pq.top(); pq.pop();
        int b = pq.top(); pq.pop();
        pool.push_back({pool[a].freq + pool[b].freq, a, b, -1});
        pq.push(static_cast<int>(pool.size()) - 1);
    }

    // Depth of every leaf = its code length. Iterative DFS (no recursion limit).
    std::vector<std::pair<int, int>> stack{{pq.top(), 0}};
    while (!stack.empty()) {
        auto [idx, depth] = stack.back();
        stack.pop_back();
        const Node& n = pool[idx];
        if (n.sym >= 0) {
            if (depth > kMaxCodeLen) throw std::runtime_error("code length overflow");
            lens[n.sym] = static_cast<uint8_t>(depth);
        } else {
            stack.push_back({n.left, depth + 1});
            stack.push_back({n.right, depth + 1});
        }
    }
    return lens;
}

EncodeTable makeEncodeTable(const LengthTable& lens) {
    EncodeTable t;
    t.len = lens;
    uint64_t code = 0;
    int prevLen = 0;
    for (int s : canonicalOrder(lens)) {
        code <<= (lens[s] - prevLen);   // moving to a longer length: append zeros
        t.code[s] = code++;
        prevLen = lens[s];
    }
    return t;
}

DecodeTable makeDecodeTable(const LengthTable& lens) {
    DecodeTable t;
    const std::vector<int> order = canonicalOrder(lens);
    for (int s : order) {
        if (lens[s] > kMaxCodeLen) throw std::runtime_error("corrupt code length");
        ++t.count[lens[s]];
        t.maxLen = std::max<int>(t.maxLen, lens[s]);
        t.symbols.push_back(static_cast<uint8_t>(s));
    }
    uint64_t code = 0;
    uint32_t index = 0;
    for (int len = 1; len <= t.maxLen; ++len) {
        t.firstCode[len] = code;
        t.firstIndex[len] = index;
        if (code + t.count[len] > (uint64_t{1} << len))
            throw std::runtime_error("corrupt code lengths (over-subscribed)");
        index += static_cast<uint32_t>(t.count[len]);
        code = (code + t.count[len]) << 1;
    }
    return t;
}

}  // namespace hz
