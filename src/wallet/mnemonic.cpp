// Copyright (c) 2026 The Verge Core developers
// Distributed under the MIT software license, see the accompanying file COPYING.

#include <wallet/mnemonic.h>

#include <wallet/bip39_english.h>
#include <chainparams.h>
#include <chainparamsbase.h>
#include <crypto/common.h>
#include <crypto/hmac_sha512.h>
#include <crypto/sha256.h>
#include <pos/pqcrypto.h>
#include <random.h>
#include <hash.h>
#include <util/strencodings.h>

#include <openssl/evp.h>

#include <algorithm>
#include <cstring>
#include <iterator>

namespace wallet_mnemonic {
namespace {

static constexpr size_t MAX_INPUT_BYTES = 4096;
static constexpr uint32_t HARDENED = 1U << 31;
static_assert(sizeof(BIP39_ENGLISH_WORDS) / sizeof(*BIP39_ENGLISH_WORDS) == 2048,
              "BIP39 requires exactly 2048 English words");

bool CanonicalMnemonic(const SecureString& input, SecureString& sentence, std::string& error,
                       CKeyingMaterial* entropy_out = nullptr)
{
    if (input.size() > MAX_INPUT_BYTES) {
        error = "Mnemonic must be at most 4096 bytes";
        return false;
    }
    std::vector<unsigned int, secure_allocator<unsigned int>> words;
    sentence.clear();
    size_t begin = 0;
    while (begin < input.size()) {
        while (begin < input.size() && IsSpace(input[begin])) ++begin;
        if (begin == input.size()) break;
        size_t end = begin;
        while (end < input.size() && !IsSpace(input[end])) ++end;
        SecureString word(input.begin() + begin, input.begin() + end);
        const auto found = std::lower_bound(std::begin(BIP39_ENGLISH_WORDS), std::end(BIP39_ENGLISH_WORDS), word,
            [](const char* entry, const SecureString& value) { return std::strcmp(entry, value.c_str()) < 0; });
        if (word.find('\0') != SecureString::npos || found == std::end(BIP39_ENGLISH_WORDS) || word != *found) {
            error = "Mnemonic contains a word outside the English BIP39 word list";
            return false;
        }
        words.push_back(found - std::begin(BIP39_ENGLISH_WORDS));
        if (words.size() > 24) break;
        if (!sentence.empty()) sentence.push_back(' ');
        sentence += word;
        begin = end;
    }
    if (words.size() != 18 && words.size() != 24) {
        error = "Mnemonic must contain 18 or 24 English BIP39 words";
        return false;
    }
    const size_t entropy_bits = words.size() * 11 * 32 / 33;
    CKeyingMaterial entropy(entropy_bits / 8, 0);
    unsigned int checksum = 0;
    for (size_t bit = 0; bit < words.size() * 11; ++bit) {
        const unsigned int value = (words[bit / 11] >> (10 - bit % 11)) & 1;
        if (bit < entropy_bits) entropy[bit / 8] |= value << (7 - bit % 8);
        else checksum = (checksum << 1) | value;
    }
    CKeyingMaterial hash(CSHA256::OUTPUT_SIZE);
    CSHA256().Write(entropy.data(), entropy.size()).Finalize(hash.data());
    const size_t checksum_bits = words.size() * 11 - entropy_bits;
    if (checksum != (hash[0] >> (8 - checksum_bits))) {
        error = "Invalid BIP39 mnemonic checksum";
        return false;
    }
    if (entropy_out) *entropy_out = std::move(entropy);
    return true;
}

CKeyingMaterial Hmac(const unsigned char* key, size_t key_size,
                     const unsigned char* data, size_t data_size)
{
    CKeyingMaterial result(CHMAC_SHA512::OUTPUT_SIZE);
    CHMAC_SHA512(key, key_size).Write(data, data_size).Finalize(result.data());
    return result;
}

CKeyingMaterial Extract(const char* domain, const CKeyingMaterial& input)
{
    return Hmac(reinterpret_cast<const unsigned char*>(domain), std::strlen(domain), input.data(), input.size());
}

// Profile v1 needs only one SHA-512 HKDF expansion block, with counter byte 1.
CKeyingMaterial Expand(const CKeyingMaterial& root, std::vector<unsigned char> info, size_t size)
{
    info.push_back(1);
    auto result = Hmac(root.data(), root.size(), info.data(), info.size());
    result.resize(size);
    return result;
}

void AppendIndex(std::vector<unsigned char>& bytes, uint32_t index)
{
    unsigned char encoded[4];
    WriteBE32(encoded, index);
    bytes.insert(bytes.end(), std::begin(encoded), std::end(encoded));
}

} // namespace

CTxDestination DerivedKey::Destination() const
{
    if (IsPQ()) return PQKeyHash(pos::experimental::GetMLDSA44KeyId(public_key));
    return legacy_key.GetPubKey().GetID();
}

bool CreateMnemonic(SecureString& mnemonic)
{
    CKeyingMaterial entropy(32);
    GetStrongRandBytes(entropy.data(), entropy.size());
    return EntropyToMnemonic(entropy, mnemonic);
}

bool EntropyToMnemonic(const CKeyingMaterial& entropy, SecureString& mnemonic)
{
    mnemonic.clear();
    if (entropy.size() != 24 && entropy.size() != 32) return false;
    CKeyingMaterial data = entropy, hash(CSHA256::OUTPUT_SIZE);
    CSHA256().Write(entropy.data(), entropy.size()).Finalize(hash.data());
    data.push_back(hash[0]);
    const size_t words = entropy.size() * 8 * 33 / 32 / 11;
    for (size_t word = 0; word < words; ++word) {
        unsigned int index = 0;
        for (size_t bit = word * 11; bit < (word + 1) * 11; ++bit) {
            index = (index << 1) | ((data[bit / 8] >> (7 - bit % 8)) & 1);
        }
        if (word != 0) mnemonic.push_back(' ');
        mnemonic += BIP39_ENGLISH_WORDS[index];
    }
    return true;
}

bool MnemonicToEntropy(const SecureString& mnemonic, CKeyingMaterial& entropy, std::string& error)
{
    entropy.clear();
    SecureString sentence;
    return CanonicalMnemonic(mnemonic, sentence, error, &entropy);
}

uint256 GetHDSeedId(const CKeyingMaterial& account_seed)
{
    if (account_seed.size() != 64) return {};
    CHashWriter hash(SER_GETHASH, 0);
    hash << std::string("Verge/PQWallet/SeedId/v1") << account_seed;
    return hash.GetHash();
}

bool MnemonicToSeed(const SecureString& mnemonic, CKeyingMaterial& seed, std::string& error)
{
    seed.clear();
    SecureString sentence;
    if (!CanonicalMnemonic(mnemonic, sentence, error)) return false;
    // vergexvr's 18-word wallets use an empty BIP39 passphrase. English words
    // and this fixed salt are ASCII and therefore already NFKD-normalized.
    static const unsigned char salt[] = {'m', 'n', 'e', 'm', 'o', 'n', 'i', 'c'};
    seed.resize(64);
    if (PKCS5_PBKDF2_HMAC(sentence.data(), sentence.size(),
            salt, sizeof(salt),
            2048, EVP_sha512(), seed.size(), seed.data()) != 1) {
        seed.clear();
        error = "Unable to derive BIP39 seed";
        return false;
    }
    return true;
}

bool DerivePQAccountSeed(const CKeyingMaterial& bip39_seed, const CChainParams& params,
                         uint32_t account, CKeyingMaterial& seed)
{
    seed.clear();
    if (bip39_seed.size() != 64 || account > MAX_INDEX) return false;
    const auto master = Extract("Verge/PQWallet/Recovery/v1", bip39_seed);
    const std::string domain = "Verge/PQWallet/Account/v1";
    std::vector<unsigned char> info(domain.begin(), domain.end());
    AppendIndex(info, params.GetConsensus().nPoSNetworkId);
    const auto genesis = ParseHex(params.GenesisBlock().GetHash().GetHex());
    info.insert(info.end(), genesis.begin(), genesis.end());
    AppendIndex(info, account);
    seed = Expand(master, std::move(info), 64);
    return true;
}

bool DerivePQKeySeed(const CKeyingMaterial& account_seed, uint32_t branch,
                     uint32_t index, CKeyingMaterial& seed)
{
    seed.clear();
    if (account_seed.size() != 64 || branch > 1 || index > MAX_INDEX) return false;
    const auto signing = Extract("Verge/PQWallet/MLDSA44/v1", account_seed);
    std::vector<unsigned char> info{'k', 'e', 'y'};
    AppendIndex(info, branch);
    AppendIndex(info, index);
    seed = Expand(signing, std::move(info), 32);
    return true;
}

bool DeriveKeys(const SecureString& mnemonic, const CChainParams& params, const ImportOptions& options,
                std::vector<DerivedKey>& keys, std::string& error)
{
    keys.clear();
    error.clear();
    if (options.account > MAX_INDEX || options.first > options.last || options.last > MAX_INDEX ||
        options.last - options.first >= MAX_RANGE || options.branch < -1 || options.branch > 1 ||
        (!options.legacy && !options.pq)) {
        error = "Invalid mnemonic account, branch, key type or range (maximum 1000 indices)";
        return false;
    }
    CKeyingMaterial seed, account_seed;
    if (!MnemonicToSeed(mnemonic, seed, error)) return false;
    CExtKey legacy_account;
    const uint32_t coin_type = params.NetworkIDString() == CBaseChainParams::MAIN ? 77 : 1;
    if (options.pq && !DerivePQAccountSeed(seed, params, options.account, account_seed)) return false;
    if (options.legacy) {
        CExtKey master, purpose, coin;
        master.SetSeed(seed.data(), seed.size());
        if (!master.key.IsValid() || !master.Derive(purpose, 44 | HARDENED) ||
            !purpose.Derive(coin, coin_type | HARDENED) ||
            !coin.Derive(legacy_account, options.account | HARDENED)) {
            error = "Unable to derive legacy BIP44 account";
            return false;
        }
    }
    std::vector<DerivedKey> derived;
    const int first_branch = options.branch == -1 ? 0 : options.branch;
    const int last_branch = options.branch == -1 ? 1 : options.branch;
    for (int branch = first_branch; branch <= last_branch; ++branch) {
        CExtKey legacy_branch;
        if (options.legacy && !legacy_account.Derive(legacy_branch, branch)) {
            error = "Unable to derive legacy BIP44 branch";
            return false;
        }
        for (uint32_t index = options.first; index <= options.last; ++index) {
            if (options.legacy) {
                CExtKey child;
                if (!legacy_branch.Derive(child, index)) {
                    error = "Unable to derive legacy child key";
                    return false;
                }
                DerivedKey key;
                key.legacy_key = child.key;
                const CPubKey public_key = child.key.GetPubKey();
                key.public_key.assign(public_key.begin(), public_key.end());
                key.branch = branch;
                key.index = index;
                key.path = "m/44'/" + std::to_string(coin_type) + "'/" + std::to_string(options.account) +
                    "'/" + std::to_string(branch) + "/" + std::to_string(index);
                derived.push_back(std::move(key));
            }
            if (options.pq) {
                DerivedKey key;
                pos::experimental::MLDSA44Key signing_key;
                if (!DerivePQKeySeed(account_seed, branch, index, key.pq_seed) ||
                    !signing_key.SetSeed(key.pq_seed.data(), key.pq_seed.size()) ||
                    !signing_key.GetPublicKey(key.public_key)) {
                    error = "Unable to derive ML-DSA-44 key (required backend unavailable)";
                    return false;
                }
                key.branch = branch;
                key.index = index;
                key.path = std::string(PQ_PROFILE) + "/" + std::to_string(params.GetConsensus().nPoSNetworkId) +
                    "/" + std::to_string(options.account) + "/" + std::to_string(branch) + "/" + std::to_string(index);
                derived.push_back(std::move(key));
            }
        }
    }
    keys = std::move(derived);
    return true;
}

} // namespace wallet_mnemonic
