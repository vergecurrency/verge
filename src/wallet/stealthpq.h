// Copyright (c) 2026 The Verge Core developers
// Copyright (c) 2026 Justin Valo (https://github.com/justinvforvendetta)
// Distributed under the MIT software license, see the accompanying file COPYING.

#ifndef VERGE_WALLET_STEALTHPQ_H
#define VERGE_WALLET_STEALTHPQ_H

#include <pos/pqcrypto.h>
#include <primitives/transaction.h>
#include <script/script.h>
#include <support/allocators/secure.h>
#include <uint256.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class CChainParams;
class CDataStream;
struct evp_pkey_st;

namespace stealthpq {

constexpr size_t MAX_CODE_LENGTH = 108;
using Bytes = std::vector<unsigned char>;
using ScanSeed = std::vector<unsigned char, secure_allocator<unsigned char>>;

enum class ScanStatus { NO_PROFILES, UNLOCK_REQUIRED, INCOMPLETE, CURRENT };

enum class DerivationFormat : uint8_t {
    PRERELEASE = 0,
    NETWORK_SCOPED = 1,
};

// The view data can stay available for the process lifetime after unlock.
// The wallet keystore controls access to the separate spending root.
struct Profile {
    uint256 root;
    uint256 read_key;
    uint256 commitment;
    ScanSeed scan_seed;
    Bytes master;
    DerivationFormat derivation{DerivationFormat::NETWORK_SCOPED};
    std::shared_ptr<evp_pkey_st> scan_key; // Derived in memory, never serialized.

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    void SerializationOp(Stream& s, Operation ser_action)
    {
        READWRITE(root, read_key, commitment, scan_seed, master);
        SerializeDerivation(s, ser_action);
    }

private:
    // Profiles are standalone wallet records. The original record ends at master.
    template <typename Stream>
    void SerializeDerivation(Stream& s, CSerActionUnserialize ser_action)
    {
        uint8_t format = static_cast<uint8_t>(DerivationFormat::PRERELEASE);
        if (!s.empty()) READWRITE(format);
        derivation = static_cast<DerivationFormat>(format);
    }

    template <typename Stream>
    void SerializeDerivation(Stream& s, CSerActionSerialize ser_action)
    {
        const auto format = static_cast<uint8_t>(derivation);
        if (derivation != DerivationFormat::PRERELEASE) READWRITE(format);
    }
};

struct Child {
    uint256 profile;
    Bytes ciphertext;
    Bytes public_key;

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    void SerializationOp(Stream& s, Operation ser_action)
    {
        READWRITE(profile, ciphertext, public_key);
    }
};

struct Registration {
    uint256 txid;
    int confirmations{0};
    std::string code;
    bool locked{false};
    bool broadcast{false};
    bool abandoned{false};
    bool backup_required{false}; // No wallet backup includes this profile yet.
};

// A network-checked reference to an encrypted registration.
struct Recipient {
    int height{0};
    uint256 read_key;
    uint256 commitment;
};

struct Payment {
    uint256 key_id;
    CScript announcement;
};

bool SupportsReceivingCodes(const std::string& network);
bool HasReceivingCodePrefix(const std::string& code);
bool CreateProfile(const std::string& network, const pos::experimental::MLDSA44Key& root, Profile& profile, CScript& script,
                   DerivationFormat format = DerivationFormat::NETWORK_SCOPED);
bool ValidProfile(const Profile& profile);
bool CacheScanKey(Profile& profile);
bool ValidChild(const uint256& id, const Child& child);
std::vector<unsigned char, secure_allocator<unsigned char>> WalletViewKey(
    const std::vector<unsigned char, secure_allocator<unsigned char>>& master);
bool CryptWalletRecord(const unsigned char* key, const uint256& id, bool profile, bool encrypt,
                       Bytes& record, CDataStream& plain);
std::string ReceivingCode(const CChainParams& params, int height, const Profile& profile);
bool DecodeRecipient(const CChainParams& params, const std::string& code, Recipient& recipient);
bool CreatePayment(const std::string& network, const Recipient& recipient, const CScript& script, Payment& payment);
bool PreparePayment(const std::string& network, const std::string& code, Payment& payment, std::string& error);
// Dry-run admission before persisting a registration or committing a payment.
bool CheckRelay(const CTransactionRef& tx, std::string& error);
bool ReadAnnouncement(const CScript& script, Bytes& ciphertext);
bool Recognize(const std::string& network, const Profile& profile, const Bytes& ciphertext, Bytes& public_key);
bool SpendingKey(const std::string& network, const Profile& profile, const Child& child, const pos::experimental::MLDSA44Key& root,
                 pos::experimental::MLDSA44Key& key);

} // namespace stealthpq

#endif // VERGE_WALLET_STEALTHPQ_H
