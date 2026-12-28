// Copyright (c) 2014-2016 The ShadowCoin developers
// Copyright (c) 2017-2018 The Particl Core developers
// Copyright (c) 2017-2026 The Verge Core developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef VERGE_SMSG_SMESSAGE_H
#define VERGE_SMSG_SMESSAGE_H

#include <key_io.h>
#include <net.h>
#include <serialize.h>
#include <ui_interface.h>
#include <crypto/lz4/lz4.h>
#include <smsg/keystore.h>
#include <smsg/pqcrypto.h>
#include <interfaces/handler.h>
#include <validationinterface.h>

#include <boost/signals2/signal.hpp>

#include <deque>
#include <map>
#include <memory>
#include <set>

class CWallet;

class CBitcoinAddress
{
public:
    CBitcoinAddress() = default;
    explicit CBitcoinAddress(const std::string& strAddress) { SetString(strAddress); }
    explicit CBitcoinAddress(const CKeyID& keyID) : m_destination(keyID) {}
    explicit CBitcoinAddress(const CTxDestination& dest) : m_destination(dest) {}

    bool SetString(const std::string& strAddress)
    {
        m_destination = DecodeDestination(strAddress);
        return IsValid();
    }

    bool Set(const CKeyID& keyID)
    {
        m_destination = keyID;
        return IsValid();
    }

    bool Set(const CTxDestination& dest)
    {
        m_destination = dest;
        return IsValid();
    }

    bool IsValid() const
    {
        return IsValidDestination(m_destination);
    }

    bool IsValid(int) const
    {
        return IsValid();
    }

    bool GetKeyID(CKeyID& keyID) const
    {
        if (const auto* key = boost::get<CKeyID>(&m_destination)) {
            keyID = *key;
            return true;
        }
        return false;
    }

    std::string ToString() const
    {
        return IsValid() ? EncodeDestination(m_destination) : std::string();
    }

    bool operator==(const CBitcoinAddress& other) const
    {
        return m_destination == other.m_destination;
    }

    bool operator!=(const CBitcoinAddress& other) const
    {
        return !(*this == other);
    }

    CTxDestination Get() const
    {
        return m_destination;
    }

    unsigned char getVersion() const
    {
        const auto& prefix = Params().Base58Prefix(CChainParams::PUBKEY_ADDRESS);
        return prefix.empty() ? 0 : prefix[0];
    }

private:
    CTxDestination m_destination = CNoDestination();
};

namespace smsg {

class SecMsgDB;

enum SecureMessageCodes {
    SMSG_NO_ERROR = 0,
    SMSG_GENERAL_ERROR,
    SMSG_UNKNOWN_VERSION,
    SMSG_INVALID_ADDRESS,
    SMSG_INVALID_ADDRESS_FROM,
    SMSG_INVALID_ADDRESS_TO,
    SMSG_INVALID_PUBKEY,
    SMSG_PUBKEY_MISMATCH,
    SMSG_PUBKEY_EXISTS,
    SMSG_PUBKEY_NOT_EXISTS,
    SMSG_KEY_EXISTS,
    SMSG_KEY_NOT_EXISTS,
    SMSG_UNKNOWN_KEY,
    SMSG_UNKNOWN_KEY_FROM,
    SMSG_ALLOCATE_FAILED,
    SMSG_MAC_MISMATCH,
    SMSG_WALLET_UNSET,
    SMSG_WALLET_NO_PUBKEY,
    SMSG_WALLET_NO_KEY,
    SMSG_WALLET_LOCKED,
    SMSG_DISABLED,
    SMSG_UNKNOWN_MESSAGE,
    SMSG_PAYLOAD_OVER_SIZE,
    SMSG_TIME_IN_FUTURE,
    SMSG_TIME_EXPIRED,
    SMSG_INVALID_HASH,
    SMSG_CHECKSUM_MISMATCH,
    SMSG_SHUTDOWN_DETECTED,
    SMSG_MESSAGE_TOO_LONG,
    SMSG_COMPRESS_FAILED,
    SMSG_ENCRYPT_FAILED,
    SMSG_FUND_FAILED,
    SMSG_FUND_NOT_READY,
    SMSG_PURGED_MSG,
    SMSG_STORE_FULL,
};

const unsigned int SMSG_HDR_LEN        = 104;               // length of unencrypted header, 4 + 2 + 1 + 8 + 16 + 33 + 32 + 4 + 4
const unsigned int SMSG_PL_HDR_LEN     = 1+20+65+4;         // length of encrypted header in payload

const unsigned int SMSG_BUCKET_LEN     = 60 * 60 * 1;       // seconds
const unsigned int SMSG_RETENTION_OLD  = 60 * 60 * 48;      // seconds

const unsigned int SMSG_SECONDS_IN_DAY = 86400;
const unsigned int SMSG_MAX_PAID_TTL   = SMSG_SECONDS_IN_DAY * 31;        // seconds
const unsigned int SMSG_RETENTION      = SMSG_MAX_PAID_TTL;
const unsigned int SMSG_SEND_DELAY     = 2;                 // seconds, SecureMsgSendData will delay this long between firing
const unsigned int SMSG_THREAD_DELAY   = 30;
const unsigned int SMSG_THREAD_LOG_GAP = 6;

const unsigned int SMSG_TIME_LEEWAY    = 24;
const unsigned int SMSG_TIME_IGNORE    = 90;                // seconds a peer is ignored for if they fail to deliver messages for a smsgWant
const unsigned int SMSG_RATE_WINDOW    = 60;                // seconds
const unsigned int SMSG_MAX_MSGS_PER_WINDOW = 240;
const unsigned int SMSG_MAX_BYTES_PER_WINDOW = 1024 * 1024;
const unsigned int SMSG_MAX_INV_BUCKETS = (SMSG_RETENTION / SMSG_BUCKET_LEN) + 1;
const unsigned int SMSG_MAX_SHOW_BUCKETS = SMSG_MAX_INV_BUCKETS;
const unsigned int SMSG_MAX_HAVE_TOKENS = 4096;
const unsigned int SMSG_MAX_WANT_TOKENS = 500;
const unsigned int SMSG_MAX_MSG_PAYLOAD_BYTES = 128 * 1024;
const unsigned int SMSG_MAX_RECENT_REJECTED_TOKENS = 8192;


const unsigned int SMSG_MAX_MSG_BYTES  = 512;               // the user input part
const unsigned int SMSG_MAX_AMSG_BYTES = 512;               // the user input part (ANON)
const unsigned int SMSG_MAX_MSG_BYTES_PAID = 5 * 1024;      // the user input part (Paid)
const uint64_t SMSG_LOCAL_STORAGE_CAP_BYTES = 1024ULL * 1024ULL * 1024ULL;

// Max size of payload worst case compression
const unsigned int SMSG_MAX_MSG_WORST = LZ4_COMPRESSBOUND(SMSG_MAX_MSG_BYTES+SMSG_PL_HDR_LEN);
const unsigned int SMSG_MAX_MSG_WORST_PAID = LZ4_COMPRESSBOUND(SMSG_MAX_MSG_BYTES_PAID+SMSG_PL_HDR_LEN);
// AES-CBC padding can add one full block; paid messages append a funding txid.
const unsigned int SMSG_MAX_MSG_WORST_PAID_ENCRYPTED = SMSG_MAX_MSG_WORST_PAID + 16 + 32;
const unsigned int SMSG_MAX_PQ_PAYLOAD = MLKEM768_CIPHERTEXT_SIZE + 1 + PQ_MESSAGING_PUBLIC_SIZE +
    4 + SMSG_MAX_MSG_BYTES_PAID + pos::MLDSA44_SIGNATURE_SIZE + 32;
const unsigned int SMSG_MAX_RELAY_PAYLOAD = SMSG_MAX_PQ_PAYLOAD;

static const int MIN_SMSG_PROTO_VERSION = 90007;

void DeriveSmsgKeys(const uint256& ecdhSecret,
                    const uint8_t* ephemeralPubkey,
                    const CKeyID& destination,
                    const uint8_t* iv,
                    std::vector<uint8_t>& key_e,
                    std::vector<uint8_t>& key_m);

int ValidateDecryptedPayloadShape(const std::vector<uint8_t>& vchPayload, bool* fFromAnonymousOut = nullptr, uint32_t* lenDataOut = nullptr, uint32_t* lenPlainOut = nullptr, uint32_t maxPlainBytes = 0);

const CAmount SMSG_PAID_MSG_FEE = 1;                       // 0.000001 XVG marker

#define SMSG_MASK_UNREAD (1 << 0)

class SecMsgStored;

// Inbox db changed, called with lock cs_smsgDB held.
extern boost::signals2::signal<void (SecMsgStored &inboxHdr)> NotifySecMsgInboxChanged;

// Outbox db changed, called with lock cs_smsgDB held.
extern boost::signals2::signal<void (SecMsgStored &outboxHdr)> NotifySecMsgOutboxChanged;

// Wallet unlocked, called after all messages received while locked have been processed.
extern boost::signals2::signal<void ()> NotifySecMsgWalletUnlocked;


uint32_t SMSGGetSecondsInDay();

inline bool GetFundingTxid(const uint8_t *pPayload, size_t nPayload, uint256 &txid)
{
    if (!pPayload || nPayload < 32) {
        return false;
    }
    memcpy(txid.begin(), pPayload+(nPayload-32), 32);
    return true;
};

#pragma pack(push, 1)
class SecureMessage
{
public:
    SecureMessage() {};
    SecureMessage(bool fPaid, size_t nDaysRetention)
    {
        if (fPaid) {
            version[0] = 3;
            version[1] = 0;

            nonce[0] = nDaysRetention;
        }
    };
    ~SecureMessage()
    {
        if (pPayload) {
            delete[] pPayload;
        }
        pPayload = nullptr;
    };

    void SetNull()
    {
        memset(iv, 0, 16);
        memset(cpkR, 0, 33);
        memset(mac, 0, 32);
    };

    bool IsPaidVersion() const
    {
        return version[0] == 3;
    };

    bool GetFundingTxid(uint256 &txid) const
    {
        if (version[0] != 3) {
            return false;
        }
        return smsg::GetFundingTxid(pPayload, nPayload, txid);
    };

    uint8_t *data()
    {
        return &hash[0];
    };

    const uint8_t *data() const
    {
        return &hash[0];
    };

    uint8_t hash[4] = {0, 0, 0, 0};
    uint8_t version[2] = {2, 2};
    uint8_t flags = 0;
    int64_t timestamp = 0;
    uint8_t iv[16];
    uint8_t cpkR[33];
    uint8_t mac[32];
    uint8_t nonce[4] = {0, 0, 0, 0}; // nDaysRetention when paid message
    uint32_t nPayload = 0;
    uint8_t *pPayload = nullptr;
};
#pragma pack(pop)

class MessageData
{
// Decrypted SecureMessage data
public:
    int64_t               timestamp;
    std::string           sToAddress;
    std::string           sFromAddress;
    std::vector<uint8_t>  vchMessage;         // null terminated plaintext
    bool                 post_quantum = false;
    std::string          sender_fingerprint;
};

bool IsPQSmsg(const SecureMessage& message);
bool EncryptPQEnvelope(SecureMessage& message, const PQMessagingPublicKey& recipient,
                       const PQMessagingKey* sender_key, const PQMessagingPublicKey* sender,
                       const std::string& plaintext);
bool DecryptPQEnvelope(const SecureMessage& message, const uint8_t* payload, uint32_t size,
                       const CKey& classical, const PQMessagingKey& recipient_key,
                       const PQMessagingPublicKey& recipient, MessageData& plaintext,
                       PQMessagingPublicKey& sender);

class SecMsgToken
{
public:
    SecMsgToken() {};
    SecMsgToken(int64_t ts, const uint8_t *p, int np, long int o, uint8_t ttl_)
    {
        timestamp = ts;

        if (np < 8) {
            memset(sample, 0, 8);
        } else {
            memcpy(sample, p, 8);
        }
        offset = o;
        ttl = ttl_;
    };

    bool operator <(const SecMsgToken &y) const
    {
        if (timestamp == y.timestamp) {
            return memcmp(sample, y.sample, 8) < 0;
        }
        return timestamp < y.timestamp;
    };

    std::string ToString() const;

    int64_t timestamp;
    uint8_t sample[8];    // first 8 bytes of payload
    int64_t offset;       // offset
    mutable uint8_t ttl;  // days
};

class SecMsgPurged // Purged token marker
{
public:
    SecMsgPurged() {};
    SecMsgPurged(int64_t ts, int64_t tp)
    {
        timestamp = ts;
        memset(sample, 0, 8);
        timepurged = tp;
    };

    bool operator <(const SecMsgPurged &y) const
    {
        if (timestamp == y.timestamp) {
            return memcmp(sample, y.sample, 8) < 0;
        }
        return timestamp < y.timestamp;
    };

    template<typename Stream>
    void Serialize(Stream &s) const
    {
        s << timestamp;
        s.write((char*)&sample[0], sizeof(sample));
        s << timepurged;
    };
    template <typename Stream>
    void Unserialize(Stream& s)
    {
        s >> timestamp;
        s.read((char*)&sample[0], sizeof(sample));
        s >> timepurged;
    };

    int64_t timestamp;
    uint8_t sample[8];
    int64_t timepurged;
};

class SecMsgBucket
{
public:
    SecMsgBucket()
    {
        timeChanged     = 0;
        hash            = 0;
        nLockCount      = 0;
        nLockPeerId     = 0;
        nLeastTTL       = 0;
        nActive         = 0;
    };

    void hashBucket();
    size_t CountActive();

    int64_t               timeChanged;
    uint32_t              hash;           // token set should get ordered the same on each node
    uint32_t              nLockCount;     // set when smsgWant first sent, unset at end of smsgMsg, ticks down in ThreadSecureMsg()
    uint32_t              nLeastTTL;      // lowest ttl in days of messages in bkt
    uint32_t              nActive;        // Number of untimedout messages in bucket
    NodeId                nLockPeerId;    // id of peer that bucket is locked for
    std::set<SecMsgToken> setTokens;
};

class SecMsgAddress
{
public:
    SecMsgAddress() {};
    SecMsgAddress(CKeyID addr, bool receiveOn, bool receiveAnon)
    {
        address         = addr;
        fReceiveEnabled = receiveOn;
        fReceiveAnon    = receiveAnon;
    };

    CKeyID address;
    bool fReceiveEnabled;
    bool fReceiveAnon;

    size_t GetSerializeSize(int nType, int nVersion) const
    {
        return 22;
    };
    template<typename Stream>
    void Serialize(Stream &s) const
    {
        s << address;
        s << fReceiveEnabled;
        s << fReceiveAnon;
    };
    template <typename Stream>
    void Unserialize(Stream& s)
    {
        s >> address;
        s >> fReceiveEnabled;
        s >> fReceiveAnon;
    };
};

class SecMsgOptions
{
public:
    SecMsgOptions()
    {
        // Default options
        fNewAddressRecv = true;
        fNewAddressAnon = true;
        fScanIncoming   = false;
    };

    bool fNewAddressRecv;
    bool fNewAddressAnon;
    bool fScanIncoming;
};

class SecMsgStored
{
public:
    int64_t              timeReceived;
    uint8_t              status;         // read etc
    uint16_t             folderId;
    CKeyID               addrTo;         // when in owned addr, when sent remote addr
    CKeyID               addrOutbox;     // owned address this copy was encrypted with
    std::vector<uint8_t> vchMessage;     // message header + encryped payload

    size_t GetSerializeSize(int nType, int nVersion) const
    {
        return sizeof(timeReceived) + sizeof(status) + sizeof(folderId) + 20 + 20 +
            GetSizeOfCompactSize(vchMessage.size()) + vchMessage.size() * sizeof(uint8_t);
    };
    template<typename Stream>
    void Serialize(Stream &s) const
    {
        s << timeReceived;
        s << status;
        s << folderId;
        s << addrTo;
        s << addrOutbox;
        s << vchMessage;
    };
    template <typename Stream>
    void Unserialize(Stream &s)
    {
        s >> timeReceived;
        s >> status;
        s >> folderId;
        s >> addrTo;
        s >> addrOutbox;
        s >> vchMessage;
    };
};

void AddOptions();
const char *GetString(size_t errorCode);

extern bool fSecMsgEnabled;
class CSMSG : public CValidationInterface
{
public:
    int BuildBucketSet();
    int BuildPurgedSets();
    int AddWalletAddresses();
    int LoadKeyStore();

    int ReadIni();
    int WriteIni();

    bool Start(std::shared_ptr<CWallet> pwalletIn, bool fDontStart, bool fScanChain);
    bool Shutdown();

    bool Enable(std::shared_ptr<CWallet> pwallet);
    bool Disable();

    int ReceiveData(CNode *pfrom, const std::string &strCommand, CDataStream &vRecv);
    bool SendData(CNode *pto, bool fSendTrickle);

    bool ScanBlock(const CBlock &block);
    bool ScanChainForPublicKeys(CBlockIndex *pindexStart);
    bool ScanBlockChain();
    bool ScanBuckets();

    int ManageLocalKey(CKeyID &keyId, ChangeType mode);
    int WalletUnlocked();
    int WalletKeyChanged(CKeyID &keyId, const std::string &sLabel, ChangeType mode);

    int ScanMessage(const uint8_t *pHeader, const uint8_t *pPayload, uint32_t nPayload, bool reportToGui);

    int GetStoredKey(const CKeyID &ckid, CPubKey &cpkOut);
    int GetLocalKey(const CKeyID &ckid, CPubKey &cpkOut);
    int GetLocalPublicKey(const std::string &strAddress, std::string &strPublicKey, bool create = false);
    int GetPQPublicKey(const CKeyID& address, PQMessagingPublicKey& key, bool create = false);

    int AddAddress(std::string &address, std::string &publicKey);
    int AddLocalAddress(const std::string &sAddress);
    int ImportPrivkey(const CKey &keyIn, const std::string &sLabel);

    bool SetWalletAddressOption(const CKeyID &idk, std::string sOption, bool fValue);
    bool SetSmsgAddressOption(const CKeyID &idk, std::string sOption, bool fValue);

    int ReadSmsgKey(const CKeyID &idk, CKey &key);

    int Retrieve(const SecMsgToken &token, std::vector<uint8_t> &vchData);
    int Remove(const SecMsgToken &token);

    int Receive(CNode *pfrom, std::vector<uint8_t> &vchData);

    int CheckPurged(const SecureMessage *psmsg, const uint8_t *pPayload);

    int StoreUnscanned(const uint8_t *pHeader, const uint8_t *pPayload, uint32_t nPayload);
    int Store(const uint8_t *pHeader, const uint8_t *pPayload, uint32_t nPayload, bool fHashBucket);
    int Store(const SecureMessage &smsg, bool fHashBucket);
    int FlushMessageData(std::string &sError);
    uint64_t GetLocalStorageUsageBytes();
    size_t GetPaidFundingIndexSize();
    size_t GetRecentRejectedTokenCount();

    int Purge(std::vector<uint8_t> &vMsgId, std::string &sError);

    int Send(CKeyID &addressFrom, CKeyID &addressTo, std::string &message,
        SecureMessage &smsg, std::string &sError, bool fPaid=true,
        size_t nDaysRetention=31, bool fTestFee=false, CAmount *nFee=NULL, bool fFromFile=false);


    int HashMsg(const SecureMessage &smsg, const uint8_t *pPayload, uint32_t nPayload, uint160 &hash);
    int FundMsg(SecureMessage &smsg, const CKeyID& addressTo, std::string &sError, bool fTestFee, CAmount *nFee);

    std::vector<uint8_t> GetMsgID(const SecureMessage *psmsg, const uint8_t *pPayload);
    std::vector<uint8_t> GetMsgID(const SecureMessage &smsg);
    std::vector<uint8_t> GetFundingMsgID(const SecureMessage& smsg, const uint8_t* payload);

    int Validate(const uint8_t *pHeader, const uint8_t *pPayload, uint32_t nPayload);
    bool IsPaidFundingTxConfirmed(const uint256& txid);
    int SetHash (uint8_t *pHeader, uint8_t *pPayload, uint32_t nPayload);

    int Encrypt(SecureMessage &smsg, const CKeyID &addressFrom, const CKeyID &addressTo, const std::string &message);
    int EncryptPQ(SecureMessage& smsg, const CKeyID& from, const CKeyID& to, const std::string& message);
    int DecryptPQ(const CKey& classical, const CKeyID& address, const SecureMessage& smsg,
                  const uint8_t* payload, uint32_t size, MessageData& message);

    int Decrypt(bool fTestOnly, const CKey &keyDest, const CKeyID &address, const uint8_t *pHeader, const uint8_t *pPayload, uint32_t nPayload, MessageData &msg);
    int Decrypt(bool fTestOnly, const CKey &keyDest, const CKeyID &address, const SecureMessage &smsg, MessageData &msg);

    int Decrypt(bool fTestOnly, const CKeyID &address, const uint8_t *pHeader, const uint8_t *pPayload, uint32_t nPayload, MessageData &msg);
    int Decrypt(bool fTestOnly, const CKeyID &address, const SecureMessage &smsg, MessageData &msg);

    CCriticalSection cs_smsg; // all except inbox and outbox

    SecMsgKeyStore keyStore;
    std::map<int64_t, SecMsgBucket> buckets;
    std::vector<SecMsgAddress> addresses;
    std::set<SecMsgPurged> setPurged;
    std::set<int64_t> setPurgedTimestamps;
    std::set<SecMsgToken> setRecentRejected;
    std::deque<SecMsgToken> vRecentRejected;
    SecMsgOptions options;
    std::shared_ptr<CWallet> pwallet;
    std::unique_ptr<interfaces::Handler> m_handler_unload;

    int64_t nLastProcessedPurged = 0;

protected:
    void BlockConnected(const std::shared_ptr<const CBlock> &block, const CBlockIndex *pindex, const std::vector<CTransactionRef> &txnConflicted) override;
    void BlockDisconnected(const std::shared_ptr<const CBlock> &block) override;

public:
    struct PaidFundingRecord {
        uint256 txid;
        uint256 blockHash;
        int height = 0;
        int64_t blockTime = 0;

        template <typename Stream>
        void Serialize(Stream &s) const
        {
            s << txid;
            s << blockHash;
            s << height;
            s << blockTime;
        }

        template <typename Stream>
        void Unserialize(Stream &s)
        {
            s >> txid;
            s >> blockHash;
            s >> height;
            s >> blockTime;
        }
    };

private:
    void IndexPaidFundingTransaction(const CTransaction& tx, const uint256& blockHash, int height, int64_t blockTime, SecMsgDB* dbBatch=nullptr);
    void RemovePaidFundingTransaction(const CTransaction& tx);
    void RebuildPaidFundingIndex();
    void ClearStoredPaidFundingIndex(SecMsgDB& db);
    size_t PrunePaidFundingIndex(SecMsgDB* dbBatch=nullptr);
    bool HasConfirmedPaidFunding(const std::vector<uint8_t>& msgId, const uint256& txid);
    bool IsRecentFundingMiss(const uint256& txid, int64_t now);
    void RecordFundingMiss(const uint256& txid, int64_t now);
    void ClearFundingMiss(const uint256& txid);

    std::map<std::vector<uint8_t>, PaidFundingRecord> mapPaidFundingByMsgId;
    std::map<uint256, PaidFundingRecord> mapPaidFundingByTxid;
    std::map<uint256, int64_t> mapPaidFundingMisses;
    std::deque<uint256> vPaidFundingMisses;
    bool fRegisteredValidationInterface = false;
};

} // namespace smsg

extern smsg::CSMSG smsgModule;

#endif // VERGE_SMSG_SMESSAGE_H

