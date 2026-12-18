// Copyright (c) 2026 The Verge Core developers
// Distributed under the MIT software license, see the accompanying file COPYING.

#include <wallet/stealthpq.h>

#include <chainparams.h>
#include <chainparamsbase.h>
#include <consensus/validation.h>
#include <crypto/common.h>
#include <crypto/sha256.h>
#include <pos/pqcrypto.h>
#include <random.h>
#include <script/stealthpq.h>
#include <support/cleanse.h>
#include <util/strencodings.h>
#include <validation.h>

#include <openssl/core_names.h>
#include <openssl/evp.h>
#include <openssl/params.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <vector>

namespace stealthpq {
namespace {
constexpr int N = 256;
constexpr int Q = 8380417;
constexpr int INVERSE_N = 8347681;
constexpr char MAINNET_CODE_PREFIX[] = "vergespqmain";
constexpr char TESTNET_CODE_PREFIX[] = "vergetestspq";
constexpr char REGTEST_CODE_PREFIX[] = "vergespqreg3";
static_assert(sizeof(MAINNET_CODE_PREFIX) == sizeof(TESTNET_CODE_PREFIX) &&
              sizeof(MAINNET_CODE_PREFIX) == sizeof(REGTEST_CODE_PREFIX), "StealthPQ network prefix size");
using Polynomial = std::array<int, N>;
using Seed = std::array<unsigned char, 32>;
using PublicVector = std::array<Polynomial, 4>;
using ScanPublicKey = std::array<unsigned char, 1184>;

struct PrivateMaterial {
    std::array<unsigned char, 66> expansion{};
    std::array<unsigned char, 512> samples{};
    std::array<Polynomial, 8> polynomials{};

    ~PrivateMaterial()
    {
        memory_cleanse(expansion.data(), expansion.size());
        memory_cleanse(samples.data(), samples.size());
        memory_cleanse(polynomials.data(), sizeof(polynomials));
    }
};

const char* CodePrefix(const std::string& network)
{
    if (network == CBaseChainParams::MAIN) return MAINNET_CODE_PREFIX;
    if (network == CBaseChainParams::TESTNET) return TESTNET_CODE_PREFIX;
    if (network == CBaseChainParams::REGTEST) return REGTEST_CODE_PREFIX;
    return nullptr;
}

bool Shake(const EVP_MD* algorithm, const void* in, size_t in_size, unsigned char* out, size_t out_size,
           const void* suffix = nullptr, size_t suffix_size = 0)
{
    const std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> ctx(EVP_MD_CTX_new(), EVP_MD_CTX_free);
    return ctx && EVP_DigestInit_ex(ctx.get(), algorithm, nullptr) == 1 &&
        EVP_DigestUpdate(ctx.get(), in, in_size) == 1 &&
        (!suffix_size || EVP_DigestUpdate(ctx.get(), suffix, suffix_size) == 1) &&
        EVP_DigestFinalXOF(ctx.get(), out, out_size) == 1;
}

int Reduce(int64_t value)
{
    const int residue = value % Q;
    return residue < 0 ? residue + Q : residue;
}

const Polynomial& TwiddleFactors()
{
    static const Polynomial factors = [] {
        Polynomial result{};
        int power = 1;
        for (int index = 0; index < N; ++index) {
            int reversed = 0;
            for (int bits = index, i = 0; i < 8; ++i, bits >>= 1) {
                reversed = (reversed << 1) | (bits & 1);
            }
            result[reversed] = power;
            power = Reduce(int64_t{power} * 1753);
        }
        return result;
    }();
    return factors;
}

void ForwardNTT(Polynomial& values)
{
    const auto& factors = TwiddleFactors();
    int root = 0;
    for (int width = N / 2; width >= 1; width /= 2) {
        for (int first = 0; first < N; first += 2 * width) {
            const int factor = factors[++root];
            for (int i = first; i < first + width; ++i) {
                const int x = values[i];
                const int y = Reduce(int64_t{factor} * values[i + width]);
                values[i] = Reduce(x + y);
                values[i + width] = Reduce(x - y);
            }
        }
    }
}

void InverseNTT(Polynomial& values)
{
    const auto& factors = TwiddleFactors();
    int root = N;
    for (int width = 1; width < N; width *= 2) {
        for (int first = 0; first < N; first += 2 * width) {
            const int factor = factors[--root];
            for (int i = first; i < first + width; ++i) {
                const int x = values[i];
                const int y = values[i + width];
                values[i] = Reduce(x + y);
                values[i + width] = Reduce(int64_t{factor} * (y - x));
            }
        }
    }
    for (int& value : values) value = Reduce(int64_t{value} * INVERSE_N);
}

bool ExpandPrivate(const Seed& seed, const char* domain, PrivateMaterial& material)
{
    auto& expansion = material.expansion;
    if (!Shake(EVP_shake256(), domain, std::strlen(domain), expansion.data(), 64,
               seed.data(), seed.size())) return false;
    for (size_t i = 0; i < material.polynomials.size(); ++i) {
        expansion[64] = i; // The polynomial number is a two-byte little-endian suffix.
        auto& samples = material.samples;
        if (!Shake(EVP_shake256(), expansion.data(), expansion.size(), samples.data(), samples.size())) return false;
        auto& polynomial = material.polynomials[i];
        int coefficient = 0;
        for (unsigned char byte : samples) {
            for (const int nibble : {byte & 15, byte >> 4}) {
                if (nibble < 15 && coefficient < N) polynomial[coefficient++] = 1 - nibble % 3;
            }
        }
        if (coefficient != N) return false;
    }
    return true;
}

bool MatrixPolynomial(const std::array<unsigned char, 34>& seed, Polynomial& polynomial)
{
    std::array<unsigned char, 2048> bytes{};
    if (!Shake(EVP_shake128(), seed.data(), seed.size(), bytes.data(), bytes.size())) return false;
    int coefficient = 0;
    for (size_t i = 0; i + 2 < bytes.size() && coefficient < N; i += 3) {
        const int value = bytes[i] | (bytes[i + 1] << 8) | ((bytes[i + 2] & 0x7f) << 16);
        if (value < Q) polynomial[coefficient++] = value;
    }
    return coefficient == N;
}

bool DerivePublicVector(const Seed& seed, const char* domain, PublicVector& result, std::array<unsigned char, 34>& matrix_seed)
{
    static const char matrix_domain[] = "Verge experimental regtest shared matrix";
    PrivateMaterial material;
    if (!ExpandPrivate(seed, domain, material) ||
        !Shake(EVP_shake256(), matrix_domain, sizeof(matrix_domain) - 1, matrix_seed.data(), 32)) return false;

    for (size_t col = 0; col < result.size(); ++col) ForwardNTT(material.polynomials[col]);
    for (size_t row = 0; row < result.size(); ++row) {
        auto& product = result[row];
        matrix_seed[33] = row;
        for (size_t col = 0; col < result.size(); ++col) {
            matrix_seed[32] = col;
            Polynomial matrix{};
            if (!MatrixPolynomial(matrix_seed, matrix)) return false;
            for (int i = 0; i < N; ++i) {
                product[i] = Reduce(product[i] + int64_t{matrix[i]} * material.polynomials[col][i]);
            }
        }
        InverseNTT(product);
        for (int i = 0; i < N; ++i) product[i] = Reduce(product[i] + material.polynomials[row + result.size()][i]);
    }
    return true;
}

constexpr size_t PACKED_VECTOR_SIZE = 4 * N * 23 / 8;
constexpr size_t CHECKSUM_SIZE = 4;
constexpr size_t PAYLOAD_SIZE = 72;
constexpr size_t PROFILE_SIZE = PACKED_VECTOR_SIZE + ScanPublicKey{}.size();
constexpr size_t NONCE_SIZE = 12;
constexpr size_t TAG_SIZE = 16;
static_assert(PROFILE_SIZE + NONCE_SIZE + TAG_SIZE == RECORD_SIZE, "StealthPQ registration payload size");
static_assert(sizeof(MAINNET_CODE_PREFIX) - 1 + PAYLOAD_SIZE * 4 / 3 == MAX_CODE_LENGTH, "StealthPQ code size");

struct Secret {
    Seed value{};
    ~Secret() { memory_cleanse(value.data(), value.size()); }
};

using KeyPtr = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;
using KeyContext = std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)>;

KeyPtr ScanKey(const Bytes& seed)
{
#if defined(OSSL_PKEY_PARAM_ML_KEM_SEED) && !defined(OPENSSL_NO_ML_KEM)
    KeyContext ctx(EVP_PKEY_CTX_new_from_name(nullptr, "ML-KEM-768", nullptr), EVP_PKEY_CTX_free);
    EVP_PKEY* key = nullptr;
    if (seed.size() != 64 || !ctx || EVP_PKEY_fromdata_init(ctx.get()) != 1) return {nullptr, EVP_PKEY_free};
    OSSL_PARAM params[] = {
        OSSL_PARAM_construct_octet_string(OSSL_PKEY_PARAM_ML_KEM_SEED, const_cast<unsigned char*>(seed.data()), seed.size()),
        OSSL_PARAM_construct_end()
    };
    if (EVP_PKEY_fromdata(ctx.get(), &key, EVP_PKEY_KEYPAIR, params) != 1) {
        EVP_PKEY_free(key);
        return {nullptr, EVP_PKEY_free};
    }
    return {key, EVP_PKEY_free};
#else
    (void)seed;
    return {nullptr, EVP_PKEY_free};
#endif
}

bool Decapsulate(const Profile& profile, const Bytes& ciphertext, Secret& shared)
{
    if (ciphertext.size() != CIPHERTEXT_SIZE) return false;
    auto key = ScanKey(profile.scan_seed);
    if (!key) return false;
    KeyContext ctx(EVP_PKEY_CTX_new_from_pkey(nullptr, key.get(), nullptr), EVP_PKEY_CTX_free);
    size_t size = shared.value.size();
    return ctx && EVP_PKEY_decapsulate_init(ctx.get(), nullptr) == 1 &&
        EVP_PKEY_decapsulate(ctx.get(), shared.value.data(), &size, ciphertext.data(), ciphertext.size()) == 1 &&
        size == shared.value.size();
}

bool MasterSeed(const pos::experimental::MLDSA44Key& root, Secret& master)
{
    std::vector<unsigned char, secure_allocator<unsigned char>> seed;
    constexpr char domain[] = "Verge StealthPQ spending root v1";
    return root.GetSeed(seed) && Shake(EVP_shake256(), domain, sizeof(domain) - 1, master.value.data(),
                                        master.value.size(), seed.data(), seed.size());
}

uint256 Commitment(const CScript& script)
{
    uint256 hash;
    CSHA256().Write(script.data(), script.size()).Finalize(hash.begin());
    return hash;
}

// The record only encrypts public receiving material. Its key is part of the code.
bool CryptRecord(const std::string& network, const uint256& key, bool encrypt, Bytes& record, Bytes& plain)
{
    if (encrypt) {
        if (plain.size() != PROFILE_SIZE) return false;
        record.resize(NONCE_SIZE + PROFILE_SIZE + TAG_SIZE);
        GetStrongRandBytes(record.data(), NONCE_SIZE);
    } else {
        if (record.size() != NONCE_SIZE + PROFILE_SIZE + TAG_SIZE) return false;
        plain.resize(PROFILE_SIZE);
    }
    const std::string aad = "Verge " + network + " SPQ record v1";
    std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)> ctx(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
    auto* cipher = record.data() + NONCE_SIZE;
    auto* tag = cipher + PROFILE_SIZE;
    int size = 0;
    unsigned char tail[EVP_MAX_BLOCK_LENGTH];
    if (!ctx || EVP_CipherInit_ex(ctx.get(), EVP_aes_256_gcm(), nullptr, key.begin(), record.data(), encrypt) != 1 ||
        EVP_CipherUpdate(ctx.get(), nullptr, &size, reinterpret_cast<const unsigned char*>(aad.data()), aad.size()) != 1 ||
        EVP_CipherUpdate(ctx.get(), encrypt ? cipher : plain.data(), &size,
                         encrypt ? plain.data() : cipher, PROFILE_SIZE) != 1 || size != PROFILE_SIZE ||
        (!encrypt && EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_TAG, TAG_SIZE, tag) != 1) ||
        EVP_CipherFinal_ex(ctx.get(), tail, &size) != 1 || size != 0) return false;
    return !encrypt || EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_GET_TAG, TAG_SIZE, tag) == 1;
}

template<typename Buffer, typename Vector>
void AppendPacked(Buffer& bytes, const Vector& vector, int width)
{
    uint32_t pending = 0;
    int bits = 0;
    for (const auto& polynomial : vector) {
        for (const int coefficient : polynomial) {
            pending |= static_cast<uint32_t>(coefficient) << bits;
            bits += width;
            while (bits >= 8) {
                bytes.push_back(pending & 0xff);
                pending >>= 8;
                bits -= 8;
            }
        }
    }
}

std::array<unsigned char, CSHA256::OUTPUT_SIZE> CodeChecksum(const char* prefix, const unsigned char* data, size_t size)
{
    std::array<unsigned char, CSHA256::OUTPUT_SIZE> digest{};
    CSHA256().Write(reinterpret_cast<const unsigned char*>(prefix), std::strlen(prefix)).Write(data, size).Finalize(digest.data());
    return digest;
}

std::string EncodeCodePayload(const std::vector<unsigned char>& bytes)
{
    auto output = EncodeBase64(bytes.data(), bytes.size());
    std::replace(output.begin(), output.end(), '+', '-');
    std::replace(output.begin(), output.end(), '/', '_');
    output.erase(output.find_last_not_of('=') + 1);
    return output;
}

bool DecodeCode(const char* prefix, const std::string& code, Bytes& bytes)
{
    if (!prefix || code.size() != MAX_CODE_LENGTH || code.compare(0, std::strlen(prefix), prefix) != 0) return false;
    auto encoded = code.substr(std::strlen(prefix));
    if (encoded.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_") != std::string::npos) return false;
    std::replace(encoded.begin(), encoded.end(), '-', '+');
    std::replace(encoded.begin(), encoded.end(), '_', '/');
    encoded.append((4 - encoded.size() % 4) % 4, '=');
    bool invalid = false;
    bytes = DecodeBase64(encoded.c_str(), &invalid);
    if (invalid || bytes.size() != PAYLOAD_SIZE ||
        code.compare(std::strlen(prefix), std::string::npos, EncodeCodePayload(bytes)) != 0) return false;

    const auto checksum = CodeChecksum(prefix, bytes.data(), bytes.size() - CHECKSUM_SIZE);
    if (!std::equal(bytes.end() - CHECKSUM_SIZE, bytes.end(), checksum.begin())) return false;

    return true;
}

bool Unpack(const Bytes& bytes, PublicVector& master)
{
    if (bytes.size() != PACKED_VECTOR_SIZE) return false;
    uint32_t pending = 0;
    int bits = 0;
    auto byte = bytes.begin();
    for (auto& polynomial : master) {
        for (int& coefficient : polynomial) {
            while (bits < 23) {
                pending |= uint32_t{*byte++} << bits;
                bits += 8;
            }
            coefficient = pending & ((1 << 23) - 1);
            if (coefficient >= Q) return false;
            pending >>= 23;
            bits -= 23;
        }
    }
    return true;
}

bool Encapsulate(ScanPublicKey& public_key, Bytes& ciphertext, Seed& shared)
{
    const std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)> importer(
        EVP_PKEY_CTX_new_from_name(nullptr, "ML-KEM-768", nullptr), EVP_PKEY_CTX_free);
    if (!importer || EVP_PKEY_fromdata_init(importer.get()) != 1) return false;
    OSSL_PARAM params[] = {
        OSSL_PARAM_construct_octet_string(OSSL_PKEY_PARAM_PUB_KEY, public_key.data(), public_key.size()),
        OSSL_PARAM_construct_end()
    };
    EVP_PKEY* raw = nullptr;
    const int imported = EVP_PKEY_fromdata(importer.get(), &raw, EVP_PKEY_PUBLIC_KEY, params);
    const std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key(raw, EVP_PKEY_free);
    if (imported != 1) return false;

    const std::unique_ptr<EVP_PKEY_CTX, decltype(&EVP_PKEY_CTX_free)> ctx(
        EVP_PKEY_CTX_new_from_pkey(nullptr, key.get(), nullptr), EVP_PKEY_CTX_free);
    if (!ctx || EVP_PKEY_public_check(ctx.get()) != 1 || EVP_PKEY_encapsulate_init(ctx.get(), nullptr) != 1) return false;
    size_t ciphertext_size = ciphertext.size();
    size_t shared_size = shared.size();
    return EVP_PKEY_encapsulate(ctx.get(), ciphertext.data(), &ciphertext_size, shared.data(), &shared_size) == 1 &&
        ciphertext_size == ciphertext.size() && shared_size == shared.size();
}

bool ChildPublic(const Bytes& packed, const Secret& shared, Bytes& pub, PublicVector* low = nullptr)
{
    PublicVector master{}, tweak{};
    std::array<unsigned char, 34> matrix{};
    if (!Unpack(packed, master) || !DerivePublicVector(shared.value, "Verge regtest payment tweak", tweak, matrix)) return false;
    for (size_t row = 0; row < master.size(); ++row) {
        for (int i = 0; i < N; ++i) {
            const int t = Reduce(master[row][i] + tweak[row][i]);
            const int high = (t + 4095) >> 13;
            master[row][i] = high;
            if (low) (*low)[row][i] = 4096 - (t - (high << 13));
        }
    }
    memory_cleanse(tweak.data(), sizeof(tweak));
    pub.assign(matrix.begin(), matrix.begin() + 32);
    AppendPacked(pub, master, 10);
    return true;
}
} // namespace

bool SupportsReceivingCodes(const std::string& network)
{
    return CodePrefix(network) != nullptr;
}

bool HasReceivingCodePrefix(const std::string& code)
{
    return code.compare(0, sizeof(MAINNET_CODE_PREFIX) - 1, MAINNET_CODE_PREFIX) == 0 ||
        code.compare(0, sizeof(TESTNET_CODE_PREFIX) - 1, TESTNET_CODE_PREFIX) == 0 ||
        code.compare(0, sizeof(REGTEST_CODE_PREFIX) - 1, REGTEST_CODE_PREFIX) == 0;
}

bool ValidProfile(const Profile& profile)
{
    PublicVector master{};
    return !profile.root.IsNull() && !profile.read_key.IsNull() && !profile.commitment.IsNull() &&
        profile.scan_seed.size() == 64 && Unpack(profile.master, master);
}

bool CreateProfile(const std::string& network, const pos::experimental::MLDSA44Key& root, Profile& profile, CScript& script)
{
    Secret master;
    PublicVector vector{};
    std::array<unsigned char, 34> matrix{};
    Bytes root_pub;
    if (!CodePrefix(network) || !root.GetPublicKey(root_pub) || !MasterSeed(root, master) ||
        !DerivePublicVector(master.value, "Verge regtest master", vector, matrix)) return false;
    profile.root = pos::experimental::GetMLDSA44KeyId(root_pub);
    profile.master.clear();
    AppendPacked(profile.master, vector, 23);
    profile.scan_seed.resize(64);
    // ML-KEM uses two independent 32-byte seeds. GetStrongRandBytes has a 32-byte limit.
    GetStrongRandBytes(profile.scan_seed.data(), 32);
    GetStrongRandBytes(profile.scan_seed.data() + 32, 32);
    auto scan = ScanKey(profile.scan_seed);
    ScanPublicKey pub{};
    size_t size = pub.size();
    if (!scan || EVP_PKEY_get_octet_string_param(scan.get(), OSSL_PKEY_PARAM_PUB_KEY, pub.data(), pub.size(), &size) != 1 ||
        size != pub.size()) return false;
    Bytes plain(profile.master), record;
    plain.insert(plain.end(), pub.begin(), pub.end());
    GetStrongRandBytes(profile.read_key.begin(), 32);
    if (!CryptRecord(network, profile.read_key, true, record, plain)) return false;
    script = Frame(FrameType::RECORD, record);
    profile.commitment = Commitment(script);

    // Fail before publishing if the installed provider cannot reconstruct and
    // sign for a destination derived from the exact record a sender will read.
    Payment payment;
    Child child;
    pos::experimental::MLDSA44Key key;
    const Bytes message{'S', 'P', 'Q', 1};
    const Bytes context{'S', 'P', 'Q', '-', 'c', 'h', 'e', 'c', 'k'};
    Bytes signature;
    return CreatePayment(network, {0, profile.read_key, profile.commitment}, script, payment) &&
        ReadAnnouncement(payment.announcement, child.ciphertext) &&
        Recognize(profile, child.ciphertext, child.public_key) &&
        pos::experimental::GetMLDSA44KeyId(child.public_key) == payment.key_id &&
        SpendingKey(profile, child, root, key) && key.Sign(message, context, signature) &&
        pos::experimental::VerifyMLDSA44(child.public_key, message, context, signature);
}

std::string ReceivingCode(const CChainParams& params, int height, const Profile& profile)
{
    const char* prefix = CodePrefix(params.NetworkIDString());
    if (!prefix || height <= 0 || !params.GetConsensus().ArePQRulesActive(height)) return {};
    Bytes body(4);
    WriteLE32(body.data(), height);
    body.insert(body.end(), profile.read_key.begin(), profile.read_key.end());
    body.insert(body.end(), profile.commitment.begin(), profile.commitment.end());
    const auto check = CodeChecksum(prefix, body.data(), body.size());
    body.insert(body.end(), check.begin(), check.begin() + CHECKSUM_SIZE);
    return prefix + EncodeCodePayload(body);
}

bool DecodeRecipient(const CChainParams& params, const std::string& code, Recipient& recipient)
{
    Bytes body;
    if (!DecodeCode(CodePrefix(params.NetworkIDString()), code, body)) return false;
    const uint32_t height = ReadLE32(body.data());
    if (!height || height > std::numeric_limits<int>::max() ||
        !params.GetConsensus().ArePQRulesActive(static_cast<int>(height))) return false;
    recipient.height = static_cast<int>(height);
    std::copy_n(body.begin() + 4, 32, recipient.read_key.begin());
    std::copy_n(body.begin() + 36, 32, recipient.commitment.begin());
    return !recipient.read_key.IsNull() && !recipient.commitment.IsNull();
}

bool CreatePayment(const std::string& network, const Recipient& recipient, const CScript& script, Payment& payment)
{
    Bytes record, plain;
    if (!ReadFrame(script, FrameType::RECORD, &record) || Commitment(script) != recipient.commitment ||
        !CryptRecord(network, recipient.read_key, false, record, plain) || plain.size() != PROFILE_SIZE) return false;
    ScanPublicKey scan{};
    std::copy(plain.begin() + PACKED_VECTOR_SIZE, plain.end(), scan.begin());
    plain.resize(PACKED_VECTOR_SIZE);
    Bytes ciphertext(CIPHERTEXT_SIZE), pub;
    Secret shared;
    if (!Encapsulate(scan, ciphertext, shared.value) || !ChildPublic(plain, shared, pub)) return false;
    payment = {pos::experimental::GetMLDSA44KeyId(pub), Frame(FrameType::NOTICE, ciphertext)};
    return true;
}

bool PreparePayment(const std::string& network, const std::string& code, Payment& payment, std::string& error)
{
    error = "Invalid StealthPQ receiving code for this network";
    Recipient recipient;
    if (network != Params().NetworkIDString() || !DecodeRecipient(Params(), code, recipient)) return false;
    CBlock block;
    {
        LOCK(cs_main);
        if (!Params().GetConsensus().ArePQRulesActive(chainActive.Height() + 1)) {
            error = "Post-quantum transfers are not active";
            return false;
        }
        if (recipient.height > chainActive.Height() ||
            !ReadBlockFromDisk(block, chainActive[recipient.height], Params().GetConsensus())) {
            error = "StealthPQ registration block unavailable. Check sync and pruning.";
            return false;
        }
    }
    error = "StealthPQ profile missing or invalid. Check the code with the recipient.";
    for (const auto& tx : block.vtx) {
        for (const auto& out : tx->vout) {
            if (out.nValue != 0 || out.scriptPubKey.size() != RECORD_SCRIPT_SIZE ||
                !CreatePayment(network, recipient, out.scriptPubKey, payment)) continue;
            error.clear();
            return true;
        }
    }
    return false;
}

bool CheckRelay(const CTransactionRef& tx, std::string& error)
{
    LOCK(cs_main);
    CValidationState state;
    bool missing = false;
    if (AcceptToMemoryPool(mempool, state, tx, &missing, nullptr, false, maxTxFee, true)) return true;
    error = missing ? "StealthPQ transaction inputs are unavailable" :
                      "Local node rejected the StealthPQ transaction: " + FormatStateMessage(state);
    return false;
}

bool ReadAnnouncement(const CScript& script, Bytes& ciphertext)
{
    return ReadFrame(script, FrameType::NOTICE, &ciphertext);
}

bool Recognize(const Profile& profile, const Bytes& ciphertext, Bytes& public_key)
{
    Secret shared;
    return Decapsulate(profile, ciphertext, shared) && ChildPublic(profile.master, shared, public_key);
}

bool SpendingKey(const Profile& profile, const Child& child, const pos::experimental::MLDSA44Key& root,
                 pos::experimental::MLDSA44Key& key)
{
    key.Reset();
    Secret shared, master;
    PrivateMaterial base, tweak;
    PublicVector low{};
    Bytes pub;
    if (!root.GetPublicKey(pub) || pos::experimental::GetMLDSA44KeyId(pub) != profile.root ||
        !MasterSeed(root, master) || !Decapsulate(profile, child.ciphertext, shared) ||
        !ChildPublic(profile.master, shared, pub, &low) || pub != child.public_key ||
        !ExpandPrivate(master.value, "Verge regtest master", base) ||
        !ExpandPrivate(shared.value, "Verge regtest payment tweak", tweak)) return false;

    // Two ternary vectors sum to coefficients in [-2, 2]. Pack the expanded
    // ML-DSA-44 key in memory only, never as a wallet seed.
    for (size_t row = 0; row < base.polynomials.size(); ++row) {
        for (int i = 0; i < N; ++i) base.polynomials[row][i] = 2 - base.polynomials[row][i] - tweak.polynomials[row][i];
    }
    using SecureBytes = std::vector<unsigned char, secure_allocator<unsigned char>>;
    constexpr char domain[] = "Verge regtest child nonce";
    SecureBytes nonce(domain, domain + sizeof(domain) - 1);
    nonce.insert(nonce.end(), master.value.begin(), master.value.end());
    nonce.insert(nonce.end(), shared.value.begin(), shared.value.end());
    SecureBytes expanded(128);
    expanded.reserve(pos::experimental::MLDSA44_EXPANDED_SIZE);
    std::copy_n(pub.begin(), 32, expanded.begin());
    if (!Shake(EVP_shake256(), nonce.data(), nonce.size(), expanded.data() + 32, 32) ||
        !Shake(EVP_shake256(), pub.data(), pub.size(), expanded.data() + 64, 64)) return false;
    AppendPacked(expanded, base.polynomials, 3);
    AppendPacked(expanded, low, 13);
    memory_cleanse(low.data(), sizeof(low));
    Bytes check;
    if (!key.SetExpanded(expanded.data(), expanded.size()) || !key.GetPublicKey(check) || check != pub) {
        key.Reset();
        return false;
    }
    return true;
}

} // namespace stealthpq
