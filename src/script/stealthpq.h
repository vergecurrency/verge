// Copyright (c) 2026 The Verge Core developers
// Copyright (c) 2026 Justin Valo (https://github.com/justinvforvendetta)
// Distributed under the MIT software license, see the accompanying file COPYING.

#ifndef VERGE_SCRIPT_STEALTHPQ_H
#define VERGE_SCRIPT_STEALTHPQ_H

#include <script/script.h>

#include <algorithm>
#include <vector>

// Wallet and relay policy must agree on the exact v1 wire format.
// These are ordinary data outputs. No script interpreter rules depend on them.
namespace stealthpq {

enum class FrameType { RECORD, NOTICE };
constexpr size_t RECORD_SIZE = 4156; // GCM nonce, encrypted profile and authentication tag.
constexpr size_t CIPHERTEXT_SIZE = 1088;
constexpr size_t RECORD_SCRIPT_SIZE = 4186;
constexpr size_t NOTICE_SCRIPT_SIZE = 1101;

inline CScript Frame(FrameType type, const std::vector<unsigned char>& data)
{
    const unsigned char tag = type == FrameType::RECORD ? 'R' : 'Q';
    CScript script;
    script << OP_RETURN << std::vector<unsigned char>{'S', 'P', tag, 1};
    for (size_t offset = 0; offset < data.size(); offset += MAX_SCRIPT_ELEMENT_SIZE) {
        script << std::vector<unsigned char>(data.begin() + offset,
            data.begin() + std::min(data.size(), offset + MAX_SCRIPT_ELEMENT_SIZE));
    }
    return script;
}

inline bool ReadFrame(const CScript& script, FrameType type, std::vector<unsigned char>* payload = nullptr)
{
    const bool record = type == FrameType::RECORD;
    if (script.size() != (record ? RECORD_SCRIPT_SIZE : NOTICE_SCRIPT_SIZE) ||
        script[0] != OP_RETURN || script[1] != 4 || script[2] != 'S' || script[3] != 'P' ||
        script[4] != (record ? 'R' : 'Q') || script[5] != 1) return false;

    auto pc = script.begin() + 6;
    auto remaining = record ? RECORD_SIZE : CIPHERTEXT_SIZE;
    if (payload) payload->clear();
    while (remaining) {
        const size_t count = std::min<size_t>(remaining, MAX_SCRIPT_ELEMENT_SIZE);
        // Full chunks and the final 516-byte record chunk use PUSHDATA2.
        // The final 48 bytes of an announcement use a direct push.
        if (count > 255) {
            if (script.end() - pc < 3 || pc[0] != OP_PUSHDATA2 ||
                pc[1] != (count & 0xff) || pc[2] != (count >> 8)) return false;
            pc += 3;
        } else {
            if (pc == script.end() || *pc++ != count) return false;
        }
        if (static_cast<size_t>(script.end() - pc) < count) return false;
        if (payload) payload->insert(payload->end(), pc, pc + count);
        pc += count;
        remaining -= count;
    }
    return pc == script.end();
}

} // namespace stealthpq

#endif // VERGE_SCRIPT_STEALTHPQ_H
