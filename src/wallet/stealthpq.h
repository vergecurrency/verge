// Copyright (c) 2026 The Verge Core developers
// Distributed under the MIT software license, see the accompanying file COPYING.

#ifndef VERGE_WALLET_STEALTHPQ_H
#define VERGE_WALLET_STEALTHPQ_H

#include <pos/pqcrypto.h>
#include <primitives/transaction.h>
#include <script/script.h>
#include <uint256.h>

#include <string>
#include <vector>

class CChainParams;

namespace stealthpq {

constexpr size_t MAX_CODE_LENGTH = 108;
using Bytes = std::vector<unsigned char>;

// Like a legacy stealth scan secret, this permits recognition while locked.
// Only the encrypted wallet keystore can supply the separate spending root.
struct Profile {
    uint256 root;
    uint256 read_key;
    uint256 commitment;
    Bytes scan_seed;
    Bytes master;

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    void SerializationOp(Stream& s, Operation ser_action)
    {
        READWRITE(root, read_key, commitment, scan_seed, master);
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
bool CreateProfile(const std::string& network, const pos::experimental::MLDSA44Key& root, Profile& profile, CScript& script);
bool ValidProfile(const Profile& profile);
std::string ReceivingCode(const CChainParams& params, int height, const Profile& profile);
bool DecodeRecipient(const CChainParams& params, const std::string& code, Recipient& recipient);
bool CreatePayment(const std::string& network, const Recipient& recipient, const CScript& script, Payment& payment);
bool PreparePayment(const std::string& network, const std::string& code, Payment& payment, std::string& error);
// Dry-run admission before persisting a registration or committing a payment.
bool CheckRelay(const CTransactionRef& tx, std::string& error);
bool ReadAnnouncement(const CScript& script, Bytes& ciphertext);
bool Recognize(const Profile& profile, const Bytes& ciphertext, Bytes& public_key);
bool SpendingKey(const Profile& profile, const Child& child, const pos::experimental::MLDSA44Key& root,
                 pos::experimental::MLDSA44Key& key);

} // namespace stealthpq

#endif // VERGE_WALLET_STEALTHPQ_H
