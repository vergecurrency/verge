// Copyright (c) 2026 The Verge Core developers
// Distributed under the MIT software license, see the accompanying file COPYING.

#ifndef VERGE_WALLET_MNEMONIC_H
#define VERGE_WALLET_MNEMONIC_H

#include <key.h>
#include <script/standard.h>
#include <wallet/crypter.h>

#include <cstdint>
#include <string>
#include <vector>

class CChainParams;

namespace wallet_mnemonic {

static constexpr uint32_t MAX_INDEX = 0x7fffffff;
static constexpr uint32_t MAX_RANGE = 1000;
static constexpr const char* PQ_PROFILE = "verge-pq-hd-v1";

struct ImportOptions {
    uint32_t account{0};
    uint32_t first{0};
    uint32_t last{19};
    int branch{-1}; // -1: receiving and change, 0: receiving, 1: change.
    bool legacy{true};
    bool pq{true};
};

struct DerivedKey {
    CKey legacy_key;
    CKeyingMaterial pq_seed;
    std::vector<unsigned char> public_key;
    std::string path;
    uint32_t branch{0};
    uint32_t index{0};

    bool IsPQ() const { return !pq_seed.empty(); }
    CTxDestination Destination() const;
};

bool CreateMnemonic(SecureString& mnemonic);
bool MnemonicToSeed(const SecureString& mnemonic, CKeyingMaterial& seed, std::string& error);
bool DerivePQAccountSeed(const CKeyingMaterial& bip39_seed, const CChainParams& params,
                         uint32_t account, CKeyingMaterial& seed);
bool DerivePQKeySeed(const CKeyingMaterial& account_seed, uint32_t branch,
                     uint32_t index, CKeyingMaterial& seed);
bool DeriveKeys(const SecureString& mnemonic, const CChainParams& params, const ImportOptions& options,
                std::vector<DerivedKey>& keys, std::string& error);

} // namespace wallet_mnemonic

#endif // VERGE_WALLET_MNEMONIC_H
