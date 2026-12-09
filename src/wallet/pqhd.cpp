// Copyright (c) 2026 The Verge Core developers
// Distributed under the MIT software license, see the accompanying file COPYING.

#include <wallet/wallet.h>

#include <chainparams.h>
#include <pos/pqcrypto.h>
#include <random.h>
#include <support/cleanse.h>
#include <util/time.h>

#include <algorithm>
#include <deque>
#include <limits>

namespace {
size_t PQPoolTarget()
{
    return static_cast<size_t>(std::max<int64_t>(1, std::min<int64_t>(10000,
        gArgs.GetArg("-keypool", DEFAULT_KEYPOOL_SIZE))));
}

bool AccountSeed(const CKeyingMaterial& entropy, const wallet_mnemonic::HDChain& chain,
                 CKeyingMaterial& account)
{
    SecureString mnemonic;
    CKeyingMaterial bip39;
    std::string error;
    return wallet_mnemonic::EntropyToMnemonic(entropy, mnemonic) &&
        wallet_mnemonic::MnemonicToSeed(mnemonic, bip39, error) &&
        wallet_mnemonic::DerivePQAccountSeed(bip39, Params(), chain.account, account);
}
}

bool CWallet::IsPQHDEnabled() const
{
    LOCK(cs_wallet);
    return !m_pq_hd_active_seed.IsNull();
}

bool CWallet::IsPQHDSeedBackedUp() const
{
    LOCK(cs_wallet);
    const auto found = m_pq_hd_seeds.find(m_pq_hd_active_seed);
    return found != m_pq_hd_seeds.end() && found->second.chain.backed_up != 0;
}

bool CWallet::GetPQHDChain(wallet_mnemonic::HDChain& chain, uint256& id) const
{
    LOCK(cs_wallet);
    const auto found = m_pq_hd_seeds.find(id.IsNull() ? m_pq_hd_active_seed : id);
    if (found == m_pq_hd_seeds.end()) return false;
    id = found->first;
    chain = found->second.chain;
    return true;
}

bool CWallet::GetPQHDKeyMetadata(const uint256& key, wallet_mnemonic::HDKeyMetadata& metadata) const
{
    LOCK(cs_wallet);
    const auto found = m_pq_hd_keys.find(key);
    if (found == m_pq_hd_keys.end()) return false;
    metadata = found->second;
    return true;
}

bool CWallet::GetPQHDAccountSeed(const uint256& id, CKeyingMaterial& account_seed) const
{
    AssertLockHeld(cs_wallet);
    LOCK(cs_KeyStore);
    account_seed.clear();
    const auto found = m_pq_hd_seeds.find(id);
    if (found == m_pq_hd_seeds.end() || IsLocked()) return false;
    CKeyingMaterial entropy = found->second.entropy;
    if (IsCrypted() && !DecryptSecret(vMasterKey, found->second.ciphertext, id, entropy)) return false;
    return entropy.size() == found->second.chain.entropy_bytes &&
        AccountSeed(entropy, found->second.chain, account_seed) &&
        wallet_mnemonic::GetHDSeedId(account_seed) == id;
}

bool CWallet::GetPQHDSeed(SecureString& mnemonic, wallet_mnemonic::HDChain& chain, uint256& id) const
{
    LOCK2(cs_wallet, cs_KeyStore);
    mnemonic.clear();
    if (IsLocked() || !GetPQHDChain(chain, id)) return false;
    CKeyingMaterial entropy = m_pq_hd_seeds.at(id).entropy;
    if (IsCrypted() && !DecryptSecret(vMasterKey, m_pq_hd_seeds.at(id).ciphertext, id, entropy)) return false;
    return entropy.size() == chain.entropy_bytes && wallet_mnemonic::EntropyToMnemonic(entropy, mnemonic);
}

bool CWallet::EnsurePQHDSeed()
{
    LOCK(cs_wallet);
    if (IsPQHDEnabled()) return true;
    if (IsLocked()) return false;
    SecureString mnemonic;
    std::string error;
    return wallet_mnemonic::CreateMnemonic(mnemonic) && SetPQHDSeed(mnemonic, 0, false, error);
}

bool CWallet::SetPQHDSeed(const SecureString& mnemonic, uint32_t account, bool backup_confirmed,
                         std::string& error)
{
    error.clear();
    CKeyingMaterial entropy, account_seed;
    wallet_mnemonic::HDChain chain;
    chain.account = account;
    chain.network = Params().GetConsensus().nPoSNetworkId;
    chain.genesis = Params().GenesisBlock().GetHash();
    chain.creation_time = GetTime();
    if (account > wallet_mnemonic::MAX_INDEX ||
        !wallet_mnemonic::MnemonicToEntropy(mnemonic, entropy, error) ||
        !AccountSeed(entropy, chain, account_seed)) {
        if (error.empty()) error = "Invalid PQ HD seed or account";
        return false;
    }
    chain.entropy_bytes = entropy.size();
    const uint256 id = wallet_mnemonic::GetHDSeedId(account_seed);
    LOCK2(cs_wallet, cs_KeyStore);
    if (IsLocked()) { error = "Unlock the wallet before setting its PQ HD seed"; return false; }
    if (id != m_pq_hd_active_seed && !m_pq_reserved_keys.empty()) {
        error = "Finish or cancel pending transactions before changing the PQ HD seed";
        return false;
    }
    const auto existing = m_pq_hd_seeds.find(id);
    if (existing == m_pq_hd_seeds.end() && m_pq_hd_seeds.size() >= 1024) {
        error = "Too many saved PQ HD seeds; use a separate wallet for additional accounts";
        return false;
    }
    PQHDSeedRecord record;
    if (existing != m_pq_hd_seeds.end()) {
        record = existing->second;
        if (record.chain.account != account || record.chain.entropy_bytes != entropy.size()) {
            error = "Existing PQ HD seed metadata does not match";
            return false;
        }
    } else {
        record.chain = chain;
        if (IsCrypted()) {
            if (!EncryptSecret(vMasterKey, entropy, id, record.ciphertext)) {
                error = "Unable to encrypt PQ HD seed";
                return false;
            }
        } else record.entropy = entropy;
    }
    if (backup_confirmed) record.chain.backed_up = 1;
    const int version = std::max(nWalletVersion, int(FEATURE_PQ_HD));
    WalletBatch batch(*database);
    if (!batch.TxnBegin()) { error = "Unable to begin PQ HD seed update"; return false; }
    if (!batch.WriteMinVersion(version) ||
        !batch.WritePQHDSeed(id, record.chain, record.entropy, record.ciphertext) ||
        !batch.WritePQHDActiveSeed(id) || !batch.TxnCommit(true)) {
        batch.TxnAbort();
        error = "Unable to durably save PQ HD seed";
        return false;
    }
    m_pq_hd_seeds[id] = std::move(record);
    m_pq_hd_active_seed = id;
    LoadMinVersion(version);
    return true;
}

bool CWallet::LoadPQHDSeed(const uint256& id, const wallet_mnemonic::HDChain& chain,
                          const CKeyingMaterial& entropy, const std::vector<unsigned char>& ciphertext)
{
    AssertLockHeld(cs_wallet);
    LOCK(cs_KeyStore);
    if (id.IsNull() || !chain.IsValid() || chain.network != Params().GetConsensus().nPoSNetworkId ||
        chain.genesis != Params().GenesisBlock().GetHash() || m_pq_hd_seeds.size() >= 1024 ||
        m_pq_hd_seeds.count(id)) return false;
    if (ciphertext.empty()) {
        CKeyingMaterial account;
        if (IsCrypted() || entropy.size() != chain.entropy_bytes || !AccountSeed(entropy, chain, account) ||
            wallet_mnemonic::GetHDSeedId(account) != id) return false;
    } else if (!entropy.empty() || ciphertext.size() != (chain.entropy_bytes / 16 + 1) * 16 || !SetCrypted()) {
        return false;
    }
    m_pq_hd_seeds.emplace(id, PQHDSeedRecord{chain, entropy, ciphertext});
    return true;
}

bool CWallet::LoadPQHDActiveSeed(const uint256& id)
{
    AssertLockHeld(cs_wallet);
    if (id.IsNull() || !m_pq_hd_active_seed.IsNull()) return false;
    m_pq_hd_active_seed = id;
    return true;
}

bool CWallet::LoadPQHDKey(const uint256& id, const wallet_mnemonic::HDKeyMetadata& metadata)
{
    AssertLockHeld(cs_wallet);
    return !id.IsNull() && !metadata.seed_id.IsNull() && metadata.branch <= 1 &&
        metadata.index <= wallet_mnemonic::MAX_INDEX && m_pq_hd_keys.emplace(id, metadata).second;
}

bool CWallet::LoadPQReceivePool(const uint256& id)
{
    AssertLockHeld(cs_wallet);
    return !id.IsNull() && m_pq_receive_pool.insert(id).second;
}

bool CWallet::CheckPQHDState() const
{
    LOCK2(cs_wallet, cs_KeyStore);
    if (m_pq_hd_seeds.empty()) return nWalletVersion < FEATURE_PQ_HD && m_pq_hd_active_seed.IsNull() &&
        m_pq_hd_keys.empty() && m_pq_receive_pool.empty();
    if (nWalletVersion < FEATURE_PQ_HD || m_pq_hd_seeds.count(m_pq_hd_active_seed) != 1) return false;
    for (const auto& item : m_pq_hd_seeds) {
        if (!item.second.chain.IsValid() || (IsCrypted() ? !item.second.entropy.empty() || item.second.ciphertext.empty()
                                                       : !item.second.ciphertext.empty())) return false;
    }
    for (const auto& item : m_pq_hd_keys) {
        const auto seed = m_pq_hd_seeds.find(item.second.seed_id);
        if (seed == m_pq_hd_seeds.end() || item.second.branch > 1 || !HavePQKey(item.first)) return false;
        const uint64_t generated = item.second.branch == 0 ? seed->second.chain.next_receive : seed->second.chain.next_change;
        if (item.second.index >= generated) return false;
        if (m_pq_internal_pool.count(item.first) && item.second.branch != 1) return false;
    }
    for (const auto& id : m_pq_receive_pool) {
        const auto key = m_pq_hd_keys.find(id);
        if (key == m_pq_hd_keys.end() || key->second.branch != 0 || m_pq_internal_pool.count(id)) return false;
    }
    return true;
}

bool CWallet::EncryptPQHDSeeds(const CKeyingMaterial& master)
{
    AssertLockHeld(cs_wallet);
    for (auto& item : m_pq_hd_seeds) {
        std::vector<unsigned char> ciphertext;
        if (!EncryptSecret(master, item.second.entropy, item.first, ciphertext) ||
            !encrypted_batch->WritePQHDSeed(item.first, item.second.chain, {}, ciphertext)) return false;
        item.second.ciphertext = std::move(ciphertext);
        memory_cleanse(item.second.entropy.data(), item.second.entropy.size());
        item.second.entropy.clear();
        item.second.entropy.shrink_to_fit();
    }
    return true;
}

bool CWallet::CheckPQHDSeeds(const CKeyingMaterial& master) const
{
    AssertLockHeld(cs_wallet);
    for (const auto& item : m_pq_hd_seeds) {
        CKeyingMaterial entropy, account;
        if (!DecryptSecret(master, item.second.ciphertext, item.first, entropy) ||
            entropy.size() != item.second.chain.entropy_bytes || !AccountSeed(entropy, item.second.chain, account) ||
            wallet_mnemonic::GetHDSeedId(account) != item.first) return false;
    }
    return true;
}

size_t CWallet::GetPQReceivePoolSize() const
{
    LOCK(cs_wallet);
    size_t count = 0;
    for (const auto& id : m_pq_receive_pool) {
        const auto key = m_pq_hd_keys.find(id);
        if (key != m_pq_hd_keys.end() && key->second.seed_id == m_pq_hd_active_seed) ++count;
    }
    return count;
}

bool CWallet::TopUpPQReceiveKeyPool(size_t target)
{
    return TopUpPQHDPool(0, target);
}

bool CWallet::TopUpPQHDPool(uint32_t branch, size_t target)
{
    LOCK2(cs_wallet, cs_KeyStore);
    if (branch > 1 || target > 10000 || IsLocked() || !EnsurePQHDSeed()) return false;
    const auto count = [&] { return branch == 0 ? GetPQReceivePoolSize() : GetPQKeyPoolSize(); };
    if (count() >= target) return true;
    CKeyingMaterial account;
    if (!GetPQHDAccountSeed(m_pq_hd_active_seed, account)) return false;
    struct Pending {
        pos::experimental::MLDSA44Key key;
        std::vector<unsigned char> public_key, ciphertext;
        CKeyingMaterial seed;
        uint256 id;
        wallet_mnemonic::HDKeyMetadata metadata;
        bool known{false};
        bool have_metadata{false};
    };
    while (count() < target) {
        auto chain = m_pq_hd_seeds.at(m_pq_hd_active_seed).chain;
        uint64_t& next = branch == 0 ? chain.next_receive : chain.next_change;
        if (next > wallet_mnemonic::MAX_INDEX) return true;
        std::deque<Pending> pending;
        const size_t missing = target - count();
        size_t added = 0;
        while (pending.size() < 500 && added < missing && next <= wallet_mnemonic::MAX_INDEX) {
            pending.emplace_back();
            auto& item = pending.back();
            item.metadata.seed_id = m_pq_hd_active_seed;
            item.metadata.branch = branch;
            item.metadata.index = static_cast<uint32_t>(next++);
            if (!wallet_mnemonic::DerivePQKeySeed(account, branch, item.metadata.index, item.seed) ||
                !item.key.SetSeed(item.seed.data(), item.seed.size()) || !item.key.GetPublicKey(item.public_key)) return false;
            item.id = pos::experimental::GetMLDSA44KeyId(item.public_key);
            if (item.id.IsNull()) return false;
            item.known = HavePQKey(item.id);
            const auto metadata = m_pq_hd_keys.find(item.id);
            item.have_metadata = metadata != m_pq_hd_keys.end();
            if (item.have_metadata && (metadata->second.seed_id != item.metadata.seed_id ||
                metadata->second.branch != branch || metadata->second.index != item.metadata.index)) return false;
            if (!item.known && IsCrypted() && !EncryptSecret(vMasterKey, item.seed, item.id, item.ciphertext)) return false;
            if (!item.known) ++added;
        }
        WalletBatch batch(*database);
        if (!batch.TxnBegin()) return false;
        bool ok = (!m_pq_first || batch.WritePQFirst()) && batch.WritePQHDSeed(m_pq_hd_active_seed, chain,
            m_pq_hd_seeds.at(m_pq_hd_active_seed).entropy, m_pq_hd_seeds.at(m_pq_hd_active_seed).ciphertext);
        for (const auto& item : pending) {
            if (!ok) break;
            if (!item.known) {
                ok = (IsCrypted() ? batch.WriteCryptedPQKey(item.public_key, item.ciphertext, false)
                                  : batch.WritePQKey(item.public_key, item.seed)) &&
                    (branch == 0 ? batch.WritePQReceivePool(item.id) : batch.WritePQPool(item.id, chain.backed_up != 0));
            }
            if (ok && !item.have_metadata) ok = batch.WritePQHDKey(item.id, item.metadata);
        }
        if (!ok || !batch.TxnCommit(true)) { batch.TxnAbort(); return false; }
        m_pq_hd_seeds.at(m_pq_hd_active_seed).chain = chain;
        for (const auto& item : pending) {
            if (!item.known) {
                const bool loaded = IsCrypted() ? CCryptoKeyStore::AddCryptedPQKey(item.public_key, item.ciphertext)
                                                : CBasicKeyStore::AddPQKey(item.key, item.public_key);
                if (!loaded) throw std::runtime_error("PQ HD keys were saved but could not be loaded; restart the wallet");
                if (branch == 0) m_pq_receive_pool.insert(item.id);
                else m_pq_internal_pool.emplace(item.id, chain.backed_up != 0);
            }
            if (!item.have_metadata) m_pq_hd_keys.emplace(item.id, item.metadata);
        }
        UpdateTimeFirstKey(1);
    }
    return true;
}

bool CWallet::GeneratePQKey(uint256& id, bool internal)
{
    LOCK2(cs_wallet, cs_KeyStore);
    id.SetNull();
    if (!EnsurePQHDSeed()) return false;
    if (!IsLocked() && !TopUpPQHDPool(internal ? 1 : 0, PQPoolTarget())) return false;
    uint32_t first = std::numeric_limits<uint32_t>::max();
    const auto consider = [&](const uint256& candidate) {
        const auto& metadata = m_pq_hd_keys.at(candidate);
        if (metadata.seed_id == m_pq_hd_active_seed && !m_pq_reserved_keys.count(candidate) &&
            (id.IsNull() || metadata.index < first)) {
            first = metadata.index;
            id = candidate;
        }
    };
    if (internal) {
        for (const auto& candidate : m_pq_internal_pool) {
            if (m_pq_hd_keys.count(candidate.first)) consider(candidate.first);
        }
    } else {
        for (const auto& candidate : m_pq_receive_pool) consider(candidate);
    }
    if (id.IsNull()) return false;
    WalletBatch batch(*database);
    if (!batch.TxnBegin() || !(internal ? batch.ErasePQPool(id) : batch.ErasePQReceivePool(id)) || !batch.TxnCommit(true)) {
        batch.TxnAbort();
        id.SetNull();
        return false;
    }
    m_pq_receive_pool.erase(id);
    m_pq_internal_pool.erase(id);
    return true;
}

void CWallet::MarkPQHDKeyUsed(const uint256& id)
{
    AssertLockHeld(cs_wallet);
    const auto used = m_pq_hd_keys.find(id);
    if (used == m_pq_hd_keys.end()) return;
    std::vector<uint256> consumed;
    const auto consider = [&](const uint256& candidate) {
        const auto& metadata = m_pq_hd_keys.at(candidate);
        if (metadata.seed_id == used->second.seed_id && metadata.branch == used->second.branch &&
            metadata.index <= used->second.index) consumed.push_back(candidate);
    };
    if (used->second.branch == 0) {
        for (const auto& candidate : m_pq_receive_pool) consider(candidate);
    } else {
        for (const auto& candidate : m_pq_internal_pool) {
            if (m_pq_hd_keys.count(candidate.first)) consider(candidate.first);
        }
    }
    if (consumed.empty()) return;
    WalletBatch batch(*database);
    if (!batch.TxnBegin()) throw std::runtime_error("Unable to persist used PQ HD addresses");
    bool ok = true;
    for (const auto& key : consumed) {
        ok = ok && (used->second.branch == 0 ? batch.ErasePQReceivePool(key) : batch.ErasePQPool(key));
    }
    if (!ok || !batch.TxnCommit(true)) {
        batch.TxnAbort();
        throw std::runtime_error("Unable to persist used PQ HD addresses");
    }
    for (const auto& key : consumed) {
        m_pq_receive_pool.erase(key);
        m_pq_internal_pool.erase(key);
        m_pq_reserved_keys.erase(key);
    }
    if (!IsLocked() && used->second.seed_id == m_pq_hd_active_seed &&
        !TopUpPQHDPool(used->second.branch, PQPoolTarget())) {
        throw std::runtime_error("Unable to replenish PQ HD recovery lookahead");
    }
}
