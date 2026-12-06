// Copyright (c) 2026 Verge
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <pos/block.h>
#include <pos/crypto.h>
#include <pos/consensus.h>
#include <chainparams.h>
#include <blockencodings.h>
#include <core_io.h>
#include <consensus/validation.h>
#include <consensus/merkle.h>
#include <hash.h>
#include <miner.h>
#include <primitives/block.h>
#include <netmessagemaker.h>
#include <net.h>
#include <protocol.h>
#include <streams.h>
#include <test/setup_common.h>
#include <timedata.h>
#include <validation.h>

#include <boost/test/unit_test.hpp>

#include <cstring>
#include <stdexcept>

extern uint64_t nLastBlockTx;
extern uint64_t nLastBlockWeight;

BOOST_FIXTURE_TEST_SUITE(pos_block_tests, BasicTestingSetup)

namespace {

pos::BlockExtension MakeExtension()
{
    pos::BlockExtension extension;
    extension.stake_proof.bond_outpoint = COutPoint(uint256S("01"), 0);
    extension.stake_proof.slot = 2;
    extension.stake_proof.snapshot_root = uint256S("03");
    extension.stake_proof.epoch_seed = uint256S("04");
    extension.stake_proof.vrf_public_key[0] = 0x02;
    std::memset(extension.stake_proof.vrf_output, 1, sizeof(extension.stake_proof.vrf_output));
    std::memset(extension.stake_proof.vrf_proof, 2, sizeof(extension.stake_proof.vrf_proof));
    std::memset(extension.stake_proof.signing_public_key, 3, sizeof(extension.stake_proof.signing_public_key));

    extension.authorization.network_id = 1;
    extension.authorization.parent_block_root = uint256S("05");
    extension.authorization.candidate_header_hash = uint256S("06");
    extension.authorization.slot = extension.stake_proof.slot;
    extension.authorization.bond_outpoint = extension.stake_proof.bond_outpoint;
    extension.authorization.stake_proof_hash =
        pos::GetTaggedHash(pos::HashDomain::STAKE_PROOF, extension.stake_proof);
    extension.authorization.fee_reward_transaction_hash = uint256S("07");
    extension.authorization.parent_randomness = uint256S("08");
    std::memset(extension.authorization.signature, 4, sizeof(extension.authorization.signature));
    return extension;
}

void SignHybridExtension(pos::BlockExtension& extension, uint32_t network = 1)
{
    unsigned char secret[32]{};
    secret[31] = 3;
    unsigned char seed[32]{};
    seed[0] = 42;
    pos::experimental::MLDSA44Key pq_key;
    BOOST_REQUIRE(pq_key.SetSeed(seed, sizeof(seed)));
    extension.version = extension.authorization.version = pos::HYBRID_POS_OBJECT_VERSION;
    auto& proof = extension.stake_proof;
    proof.version = pos::PUBLIC_STAKE_PROOF_VERSION;
    std::fill(std::begin(proof.vrf_public_key), std::end(proof.vrf_public_key), 0);
    std::fill(std::begin(proof.vrf_proof), std::end(proof.vrf_proof), 0);
    BOOST_REQUIRE(pos::GetSchnorrPublicKey(secret, proof.signing_public_key));
    auto& authorization = extension.authorization;
    authorization.network_id = network;
    authorization.stake_proof_hash = pos::GetTaggedHash(pos::HashDomain::STAKE_PROOF, proof);
    unsigned char auxiliary[32]{};
    pos::experimental::HybridPublicKey public_key;
    pos::experimental::HybridSignature signature;
    BOOST_REQUIRE(pos::experimental::SignHybrid(secret, auxiliary, pq_key, network,
        pos::experimental::HybridPurpose::BLOCK, pos::GetBlockSigningHash(authorization),
        public_key, signature));
    std::copy(signature.schnorr.begin(), signature.schnorr.end(), authorization.signature);
    authorization.pq_public_key = std::move(public_key.mldsa);
    authorization.pq_signature = std::move(signature.mldsa);
}

CBlock MakeSizedBlock(bool proof_of_stake, size_t size)
{
    CBlock block;
    block.nVersion = 2 | (proof_of_stake ? pos::BLOCK_VERSION_POS : 0);
    CMutableTransaction reward;
    reward.nTime = block.nTime;
    reward.vin.resize(1);
    reward.vin[0].prevout.SetNull();
    reward.vin[0].scriptSig = CScript() << OP_0 << OP_0;
    reward.vout.emplace_back(0, CScript() << OP_TRUE);
    block.vtx.push_back(MakeTransactionRef(reward));
    for (size_t i = 0; i < size / 50000; ++i) {
        CMutableTransaction tx;
        tx.nTime = block.nTime;
        tx.vin.emplace_back(COutPoint(uint256S("01"), i));
        CScript padding;
        padding.resize(50000);
        tx.vout.emplace_back(0, padding);
        block.vtx.push_back(MakeTransactionRef(tx));
    }
    if (proof_of_stake) {
        block.posExtension = MakeExtension();
        auto& extension = block.posExtension;
        SignHybridExtension(extension);
        block.hashPoSData = pos::ComputePoSDataHash(extension);
    }
    CMutableTransaction last(*block.vtx.back());
    const int64_t delta = static_cast<int64_t>(size) -
        static_cast<int64_t>(GetSerializeSize(block, SER_NETWORK, PROTOCOL_VERSION));
    last.vout[0].scriptPubKey.resize(
        static_cast<int64_t>(last.vout[0].scriptPubKey.size()) + delta);
    block.vtx.back() = MakeTransactionRef(last);
    block.hashMerkleRoot = BlockMerkleRoot(block);
    BOOST_REQUIRE_EQUAL(GetSerializeSize(block, SER_NETWORK, PROTOCOL_VERSION), size);
    return block;
}

} // namespace

BOOST_AUTO_TEST_CASE(proof_specific_size_boundaries_and_disk_decoder)
{
    for (const bool proof_of_stake : {false, true}) {
        const size_t maximum = GetMaxBlockWeight(proof_of_stake) / WITNESS_SCALE_FACTOR;
        CBlock block = MakeSizedBlock(proof_of_stake, maximum);
        CValidationState state;
        BOOST_CHECK(CheckBlock(block, state, Params().GetConsensus(), false, true, false));
        CDataStream stream(SER_NETWORK, PROTOCOL_VERSION);
        stream << block;
        CBlock decoded;
        BOOST_REQUIRE(DecodeHexBlk(decoded, HexStr(stream.begin(), stream.end())));
        BOOST_CHECK_EQUAL(decoded.GetHash(), block.GetHash());
        block = MakeSizedBlock(proof_of_stake, maximum + 1);
        CValidationState oversized;
        BOOST_CHECK(!CheckBlock(block, oversized, Params().GetConsensus(), false, true, false));
        BOOST_CHECK_EQUAL(oversized.GetRejectReason(), "bad-blk-length");
    }
}

BOOST_AUTO_TEST_CASE(block_transport_envelopes_do_not_expand_unrelated_messages)
{
    for (const std::string command : {NetMsgType::BLOCK, NetMsgType::CMPCTBLOCK,
                                      NetMsgType::BLOCKTXN, NetMsgType::TX, NetMsgType::POSBLOCKS}) {
        const unsigned int maximum = GetMaxProtocolMessageLength(command);
        BOOST_CHECK_EQUAL(maximum, command == NetMsgType::BLOCK ? 8000000U :
            (command == NetMsgType::CMPCTBLOCK || command == NetMsgType::BLOCKTXN ? 16000000U : 4000000U));
        for (const bool oversized : {false, true}) {
            CNode node(0, NODE_NETWORK, 0, INVALID_SOCKET, CAddress(), 0, 0, CAddress());
            CMessageHeader header(Params().MessageStart(), command.c_str(), maximum + oversized);
            CDataStream stream(SER_NETWORK, PROTOCOL_VERSION);
            stream << header;
            bool complete = false;
            BOOST_CHECK_EQUAL(node.ReceiveMsgBytes(stream.data(), stream.size(), complete), !oversized);
            BOOST_CHECK(!complete);
        }
    }
}

BOOST_AUTO_TEST_CASE(proof_specific_legacy_sigop_boundaries)
{
    for (const bool proof_of_stake : {false, true}) {
        CBlock block = MakeSizedBlock(proof_of_stake, 500000);
        const size_t allowed = GetMaxBlockSigOpsCost(proof_of_stake) / WITNESS_SCALE_FACTOR;
        for (const bool oversized : {false, true}) {
            CMutableTransaction tx(*block.vtx[1]);
            tx.vout[0].scriptPubKey.resize(allowed + oversized);
            std::fill(tx.vout[0].scriptPubKey.begin(), tx.vout[0].scriptPubKey.end(), OP_CHECKSIG);
            block.vtx[1] = MakeTransactionRef(tx);
            block.hashMerkleRoot = BlockMerkleRoot(block);
            CValidationState state;
            BOOST_CHECK_EQUAL(CheckBlock(block, state, Params().GetConsensus(), false, true, false), !oversized);
            if (oversized) BOOST_CHECK_EQUAL(state.GetRejectReason(), "bad-blk-sigops");
        }
    }
}

BOOST_AUTO_TEST_CASE(large_compact_block_falls_back_before_16bit_indexes_overflow)
{
    CBlock block;
    block.nVersion = 2 | pos::BLOCK_VERSION_POS;
    CMutableTransaction tx;
    tx.vin.resize(1);
    tx.vout.emplace_back(0, CScript() << OP_TRUE);
    block.vtx.resize(65537, MakeTransactionRef(tx));
    CBlockHeaderAndShortTxIDs compact(block, false);
    PartiallyDownloadedBlock download(&mempool);
    BOOST_CHECK(download.InitData(compact, {}) == READ_STATUS_FAILED);
}

BOOST_AUTO_TEST_CASE(corrupt_extension_does_not_invalidate_committed_header)
{
    CBlock block;
    block.nVersion = 2 | pos::BLOCK_VERSION_POS;
    block.posExtension = MakeExtension();
    CMutableTransaction reward;
    reward.nTime = block.nTime;
    reward.vin.resize(1);
    reward.vin[0].prevout.SetNull();
    reward.vin[0].scriptSig = CScript() << OP_0 << OP_0;
    reward.vout.emplace_back(0, CScript() << OP_TRUE);
    block.vtx.push_back(MakeTransactionRef(reward));
    block.hashMerkleRoot = BlockMerkleRoot(block);
    SignHybridExtension(block.posExtension);
    block.hashPoSData = pos::ComputePoSDataHash(block.posExtension);

    CBlock damaged = block;
    damaged.posExtension.authorization.signature[0] ^= 1;
    BOOST_CHECK(damaged.GetHash() == block.GetHash());
    CValidationState damaged_state;
    BOOST_CHECK(!CheckBlock(damaged, damaged_state, Params().GetConsensus()));
    BOOST_CHECK_EQUAL(damaged_state.GetRejectReason(), "bad-pos-signature");
    BOOST_CHECK(damaged_state.CorruptionPossible());
    CValidationState valid_state;
    BOOST_CHECK(CheckBlock(block, valid_state, Params().GetConsensus()));

    damaged = block;
    damaged.fChecked = false;
    std::fill(std::begin(damaged.posExtension.authorization.signature),
              std::end(damaged.posExtension.authorization.signature), 0);
    CValidationState zero_signature;
    BOOST_CHECK(!CheckBlock(damaged, zero_signature, Params().GetConsensus()));
    BOOST_CHECK_EQUAL(zero_signature.GetRejectReason(), "bad-pos-signature");
    BOOST_CHECK(zero_signature.CorruptionPossible());
    damaged = block;
    damaged.fChecked = false;
    damaged.posExtension.stake_proof.snapshot_root = uint256S("1234");
    CValidationState bad_commitment;
    BOOST_CHECK(!CheckBlock(damaged, bad_commitment, Params().GetConsensus()));
    BOOST_CHECK_EQUAL(bad_commitment.GetRejectReason(), "bad-pos-data-hash");
    BOOST_CHECK(bad_commitment.CorruptionPossible());
    damaged = block;
    damaged.fChecked = false;
    damaged.posExtension.version = pos::POS_OBJECT_VERSION;
    CValidationState damaged_version;
    BOOST_CHECK(!CheckBlock(damaged, damaged_version, Params().GetConsensus()));
    BOOST_CHECK_EQUAL(damaged_version.GetRejectReason(), "bad-pos-data-hash");
    BOOST_CHECK(damaged_version.CorruptionPossible());
    damaged = block;
    damaged.fChecked = false;
    damaged.vchBlockSig.resize(MAX_BLOCK_WEIGHT / WITNESS_SCALE_FACTOR);
    CValidationState bad_legacy_signature;
    BOOST_CHECK(damaged.GetHash() == block.GetHash());
    BOOST_CHECK(!CheckBlock(damaged, bad_legacy_signature, Params().GetConsensus()));
    BOOST_CHECK_EQUAL(bad_legacy_signature.GetRejectReason(), "bad-pos-legacy-signature");
    BOOST_CHECK(bad_legacy_signature.CorruptionPossible());
}

BOOST_AUTO_TEST_CASE(classical_pos_is_rejected_on_every_network)
{
    for (const auto network : {CBaseChainParams::MAIN, CBaseChainParams::TESTNET, CBaseChainParams::REGTEST}) {
        const auto params = CreateChainParams(network);
        CBlock block;
        block.nVersion = 2 | pos::BLOCK_VERSION_POS;
        block.posExtension = MakeExtension();
        block.hashPoSData = pos::ComputePoSDataHash(block.posExtension);
        CValidationState state;
        BOOST_CHECK(!CheckBlock(block, state, params->GetConsensus(), false, false, false));
        BOOST_CHECK_EQUAL(state.GetRejectReason(), "bad-pos-authentication-scheme");
    }
}

BOOST_AUTO_TEST_CASE(empty_collection_size_and_round_trip)
{
    const pos::BlockExtension expected = MakeExtension();
    BOOST_CHECK_EQUAL(GetSerializeSize(expected, SER_NETWORK, 0), 572U);
    BOOST_CHECK(pos::CheckStructure(expected) == pos::StructureError::NONE);

    CDataStream stream(SER_NETWORK, 0);
    stream << expected;
    pos::BlockExtension decoded;
    stream >> decoded;

    BOOST_CHECK(stream.empty());
    BOOST_CHECK_EQUAL(decoded.version, expected.version);
    BOOST_CHECK(decoded.stake_proof.bond_outpoint == expected.stake_proof.bond_outpoint);
    BOOST_CHECK(decoded.authorization.stake_proof_hash == expected.authorization.stake_proof_hash);
    BOOST_CHECK(decoded.votes.empty());
    BOOST_CHECK(decoded.block_evidence.empty());
    BOOST_CHECK(decoded.vote_evidence.empty());
    BOOST_CHECK(pos::CheckStructure(decoded) == pos::StructureError::NONE);
}

BOOST_AUTO_TEST_CASE(block_commitment_round_trip)
{
    const pos::BlockExtension extension = MakeExtension();
    const pos::BlockCommitment expected =
        pos::GetBlockCommitment(extension);
    const CScript script = pos::GetBlockCommitmentScript(expected);

    pos::BlockCommitment decoded;
    BOOST_REQUIRE(pos::ParseBlockCommitmentScript(script, decoded));
    BOOST_CHECK(decoded.stake_proof_hash == expected.stake_proof_hash);
    BOOST_CHECK(decoded.vote_root == expected.vote_root);
    BOOST_CHECK(decoded.evidence_root == expected.evidence_root);
    BOOST_CHECK(decoded.snapshot_root == expected.snapshot_root);
    BOOST_CHECK(decoded.epoch_seed == expected.epoch_seed);

    CScript trailing = script;
    trailing << OP_DROP;
    BOOST_CHECK(!pos::ParseBlockCommitmentScript(trailing, decoded));
}
BOOST_AUTO_TEST_CASE(full_block_serialization_is_proof_gated)
{
    CBlock pow_block;
    pow_block.nVersion = 2;
    pow_block.nBits = 1;
    const unsigned int pow_size = GetSerializeSize(pow_block, SER_NETWORK, 0);

    pow_block.posExtension = MakeExtension();
    BOOST_CHECK_EQUAL(GetSerializeSize(pow_block, SER_NETWORK, 0), pow_size);

    CBlock pos_block;
    pos_block.nVersion = 2 | pos::BLOCK_VERSION_POS;
    pos_block.nBits = 0;
    pos_block.posExtension = MakeExtension();
    BOOST_CHECK_EQUAL(GetSerializeSize(pos_block, SER_NETWORK, 0), pow_size + 604U);

    CDataStream stream(SER_NETWORK, 0);
    stream << pos_block;
    CBlock decoded;
    stream >> decoded;
    BOOST_CHECK(stream.empty());
    BOOST_CHECK(pos::IsPoSHeader(decoded.nVersion, decoded.nBits));
    BOOST_CHECK(decoded.posExtension.authorization.stake_proof_hash ==
                pos_block.posExtension.authorization.stake_proof_hash);
    BOOST_CHECK(pos::CheckStructure(decoded.posExtension) == pos::StructureError::NONE);
}

BOOST_AUTO_TEST_CASE(standard_mainnet_pow_headers_keep_legacy_encoding)
{
    const auto main = CreateChainParams(CBaseChainParams::MAIN);
    BOOST_CHECK(main->GenesisBlock().GetHash() == main->GetConsensus().hashGenesisBlock);
    for (const auto algorithm : {BLOCK_VERSION_SCRYPT, BLOCK_VERSION_X17,
             BLOCK_VERSION_LYRA2RE, BLOCK_VERSION_BLAKE, BLOCK_VERSION_GROESTL}) {
        for (const auto marker : {0, pos::BLOCK_VERSION_POS}) {
            CBlockHeader header = main->GenesisBlock().GetBlockHeader();
            header.nVersion = BLOCK_VERSION_STEALTH | algorithm | marker;
            header.hashPoSData = uint256S("1");
            CDataStream legacy(SER_NETWORK, PROTOCOL_VERSION);
            legacy << header.nVersion << header.hashPrevBlock << header.hashMerkleRoot
                   << header.nTime << header.nBits << header.nNonce;
            CDataStream actual(SER_NETWORK, PROTOCOL_VERSION);
            actual << header;
            BOOST_CHECK_EQUAL(actual.size(), 80U);
            BOOST_CHECK_EQUAL_COLLECTIONS(actual.begin(), actual.end(), legacy.begin(), legacy.end());
            BOOST_CHECK(header.GetHash() == header.GetPoWHash(ALGO_SCRYPT));
            BOOST_CHECK(!pos::IsPoSHeader(header.nVersion, header.nBits));
            CBlockHeader decoded;
            actual >> decoded;
            BOOST_CHECK(decoded.hashPoSData.IsNull());
            BOOST_CHECK(decoded.GetHash() == header.GetHash());
            BOOST_CHECK(actual.empty());
        }
    }
}

BOOST_AUTO_TEST_CASE(legacy_pow_blocks_and_compact_blocks_ignore_pos_marker)
{
    const auto main = CreateChainParams(CBaseChainParams::MAIN);
    for (const auto algorithm : {BLOCK_VERSION_SCRYPT, BLOCK_VERSION_X17,
             BLOCK_VERSION_LYRA2RE, BLOCK_VERSION_BLAKE, BLOCK_VERSION_GROESTL}) {
        CBlock block = main->GenesisBlock();
        block.nVersion = BLOCK_VERSION_STEALTH | algorithm | pos::BLOCK_VERSION_POS;
        block.hash.SetNull();
        block.hashPoSData = uint256S("1234");
        block.posExtension = MakeExtension();
        for (const int type : {SER_NETWORK, SER_DISK}) {
            CDataStream legacy(type, CLIENT_VERSION);
            legacy << block.nVersion << block.hashPrevBlock << block.hashMerkleRoot
                   << block.nTime << block.nBits << block.nNonce << block.vtx << block.vchBlockSig;
            CDataStream actual(type, CLIENT_VERSION);
            actual << block;
            BOOST_CHECK_EQUAL_COLLECTIONS(actual.begin(), actual.end(), legacy.begin(), legacy.end());
            CBlock decoded;
            decoded.posExtension = MakeExtension();
            actual >> decoded;
            BOOST_CHECK(actual.empty());
            BOOST_CHECK(decoded.hashPoSData.IsNull());
            BOOST_CHECK(decoded.posExtension.authorization.stake_proof_hash.IsNull());
            BOOST_CHECK(decoded.GetHash() == block.GetPoWHash(ALGO_SCRYPT));
            BOOST_CHECK(decoded.vchBlockSig == block.vchBlockSig);
            BOOST_REQUIRE_EQUAL(decoded.vtx.size(), block.vtx.size());
            BOOST_CHECK(decoded.vtx.front()->GetHash() == block.vtx.front()->GetHash());
        }
        CBlockHeaderAndShortTxIDs compact(block, false);
        CDataStream stream(SER_NETWORK, PROTOCOL_VERSION);
        stream << compact;
        CBlockHeaderAndShortTxIDs decoded;
        decoded.posExtension = MakeExtension();
        stream >> decoded;
        BOOST_CHECK(stream.empty());
        BOOST_CHECK(decoded.header.hashPoSData.IsNull());
        BOOST_CHECK(decoded.header.GetHash() == block.GetHash());
        BOOST_CHECK(decoded.posExtension.authorization.stake_proof_hash.IsNull());
        BOOST_CHECK_EQUAL(decoded.BlockTxCount(), block.vtx.size());
    }
}

BOOST_AUTO_TEST_CASE(legacy_pow_disk_indexes_ignore_pos_marker)
{
    const auto main = CreateChainParams(CBaseChainParams::MAIN);
    for (const auto algorithm : {BLOCK_VERSION_SCRYPT, BLOCK_VERSION_X17,
             BLOCK_VERSION_LYRA2RE, BLOCK_VERSION_BLAKE, BLOCK_VERSION_GROESTL}) {
        CBlockHeader header = main->GenesisBlock().GetBlockHeader();
        header.nVersion = BLOCK_VERSION_STEALTH | algorithm | pos::BLOCK_VERSION_POS;
        const uint256 hash = header.GetHash();
        CBlockIndex index(header);
        index.phashBlock = &hash;
        index.nHeight = 100;
        index.nStatus = BLOCK_VALID_SCRIPTS | BLOCK_HAVE_DATA | BLOCK_HAVE_UNDO;
        index.nTx = 1;
        index.nFile = 1;
        index.nDataPos = 100;
        index.nUndoPos = 500;
        CDiskBlockIndex disk(&index);
        disk.hashPoSData = uint256S("1234");
        CDataStream actual(SER_DISK, CLIENT_VERSION);
        actual << disk;

        CDataStream legacy(SER_DISK, CLIENT_VERSION);
        int version = CLIENT_VERSION;
        legacy << VARINT(version, VarIntMode::NONNEGATIVE_SIGNED)
               << VARINT(disk.nHeight, VarIntMode::NONNEGATIVE_SIGNED)
               << VARINT(disk.nStatus) << VARINT(disk.nTx)
               << hash << header.GetPoWHash(header.GetAlgo())
               << VARINT(disk.nFile, VarIntMode::NONNEGATIVE_SIGNED)
               << VARINT(disk.nDataPos) << VARINT(disk.nUndoPos)
               << header.nVersion << header.hashPrevBlock << header.hashMerkleRoot
               << header.nTime << header.nBits << header.nNonce;
        BOOST_CHECK_EQUAL_COLLECTIONS(actual.begin(), actual.end(), legacy.begin(), legacy.end());
        CDiskBlockIndex decoded;
        decoded.hashPoSData = uint256S("5678");
        actual >> decoded;
        BOOST_CHECK(actual.empty());
        BOOST_CHECK(decoded.hashPoSData.IsNull());
        BOOST_CHECK(decoded.GetBlockHash() == hash);
        BOOST_CHECK_EQUAL(decoded.nDataPos, disk.nDataPos);
        BOOST_CHECK_EQUAL(decoded.nUndoPos, disk.nUndoPos);
    }
}

BOOST_AUTO_TEST_CASE(pos_header_encoding_and_identity_remain_unchanged)
{
    CBlockHeader header;
    header.nVersion = BLOCK_VERSION_DEFAULT | pos::BLOCK_VERSION_POS;
    header.hashPrevBlock = uint256S("1234");
    header.hashMerkleRoot = uint256S("5678");
    header.nTime = 1800000000;
    header.hashPoSData = uint256S("abcd");
    CHashWriter expected(SER_GETHASH, 0);
    expected << header.nVersion << header.hashPrevBlock << header.hashMerkleRoot
             << header.nTime << header.nBits << header.nNonce << header.hashPoSData;
    BOOST_CHECK(header.GetHash() == expected.GetHash());
    for (const int type : {SER_NETWORK, SER_DISK}) {
        CDataStream stream(type, CLIENT_VERSION);
        stream << header;
        BOOST_CHECK_EQUAL(stream.size(), 112U);
        CBlockHeader decoded;
        stream >> decoded;
        BOOST_CHECK(stream.empty());
        BOOST_CHECK(decoded.hashPoSData == header.hashPoSData);
        BOOST_CHECK(decoded.GetHash() == header.GetHash());
    }

    CBlock malformed(header);
    malformed.nNonce = 1;
    BOOST_CHECK(pos::IsPoSHeader(malformed.nVersion, malformed.nBits));
    CValidationState state;
    BOOST_CHECK(!CheckBlock(malformed, state, Params().GetConsensus(), false, false, false));
    BOOST_CHECK_EQUAL(state.GetRejectReason(), "bad-pos-pow-fields");
}

BOOST_AUTO_TEST_CASE(full_block_serialization_ignores_client_version_flag_bits)
{
    static const int CLIENT_VERSION_27 = 27000000;
    static const int OLD_BLOCKHEADERONLY_FLAG = (1 << 17);
    BOOST_REQUIRE((CLIENT_VERSION_27 & OLD_BLOCKHEADERONLY_FLAG) != 0);
    BOOST_REQUIRE((CLIENT_VERSION_27 & SER_BLOCKHEADERONLY) == 0);

    CBlock block;
    block.nVersion = 2 | pos::BLOCK_VERSION_POS;
    block.nBits = 0;
    block.vchBlockSig = {0x30, 0x01, 0x01};
    block.posExtension = MakeExtension();

    CDataStream stream(SER_DISK, CLIENT_VERSION_27);
    stream << block;
    CBlock decoded;
    stream >> decoded;

    BOOST_CHECK(stream.empty());
    BOOST_CHECK(decoded.vchBlockSig == block.vchBlockSig);
    BOOST_CHECK(decoded.posExtension.authorization.stake_proof_hash ==
                block.posExtension.authorization.stake_proof_hash);
}

BOOST_AUTO_TEST_CASE(pos_header_serialization_omits_extension)
{
    CBlock block;
    block.nVersion = 2 | pos::BLOCK_VERSION_POS;
    block.nBits = 0;
    block.nNonce = 0;
    block.posExtension = MakeExtension();

    std::vector<CBlock> headers{block};
    CSerializedNetMsg message = CNetMsgMaker(PROTOCOL_VERSION).Make(
        SER_BLOCKHEADERONLY, NetMsgType::HEADERS, headers);
    BOOST_CHECK_EQUAL(message.data.size(), 115U);
    CDataStream stream(message.data, SER_NETWORK, PROTOCOL_VERSION);

    BOOST_CHECK_EQUAL(ReadCompactSize(stream), 1U);
    CBlock decoded;
    stream.SetVersion(stream.GetVersion() | SER_BLOCKHEADERONLY);
    stream >> decoded;
    BOOST_CHECK_EQUAL(ReadCompactSize(stream), 0U);
    BOOST_CHECK(stream.empty());
    BOOST_CHECK(pos::IsPoSHeader(decoded.nVersion, decoded.nBits));
    BOOST_CHECK(decoded.vchBlockSig.empty());
    BOOST_CHECK(decoded.posExtension.votes.empty());
    BOOST_CHECK(decoded.posExtension.authorization.stake_proof_hash.IsNull());
}

BOOST_AUTO_TEST_CASE(full_block_linkage)
{
    CMutableTransaction reward;
    reward.vin.resize(1);
    reward.vin[0].prevout.SetNull();
    reward.vout.emplace_back(0, CScript() << OP_TRUE);

    CBlock block;
    block.nVersion = 2 | pos::BLOCK_VERSION_POS;
    block.hashPrevBlock = uint256S("05");
    block.hashMerkleRoot = uint256S("09");
    block.nTime = 30;
    block.vtx.push_back(MakeTransactionRef(reward));
    block.posExtension = MakeExtension();
    block.posExtension.stake_proof.slot = 10;
    block.posExtension.authorization.slot = 10;
    block.posExtension.authorization.parent_block_root = block.hashPrevBlock;
    block.posExtension.authorization.candidate_header_hash =
        pos::GetPoSHeaderSigningHash(block);
    block.posExtension.authorization.stake_proof_hash =
        pos::GetTaggedHash(pos::HashDomain::STAKE_PROOF,
                           block.posExtension.stake_proof);
    block.posExtension.authorization.fee_reward_transaction_hash =
        block.vtx.front()->GetHash();
    block.hashPoSData = pos::ComputePoSDataHash(block.posExtension);
    block.hash.SetNull();

    BOOST_CHECK(pos::CheckLinkage(block.posExtension, block, 10, 1) ==
                pos::StructureError::NONE);

    block.posExtension.authorization.network_id = 2;
    BOOST_CHECK(pos::CheckLinkage(block.posExtension, block, 10, 1) ==
                pos::StructureError::INVALID_AUTHORIZATION);

    block.posExtension.authorization.network_id = 1;
    block.posExtension.authorization.candidate_header_hash = uint256S("10");
    BOOST_CHECK(pos::CheckLinkage(block.posExtension, block, 10, 1) ==
                pos::StructureError::INVALID_AUTHORIZATION);
}

BOOST_AUTO_TEST_CASE(unsigned_pos_authorization_is_committed_to_block_id)
{
    CBlock block;
    block.nVersion = 2 | pos::BLOCK_VERSION_POS;
    block.hashPrevBlock = uint256S("05");
    block.hashMerkleRoot = uint256S("09");
    block.nTime = 30;
    block.posExtension = MakeExtension();
    block.posExtension.authorization.candidate_header_hash =
        pos::GetPoSHeaderSigningHash(block);
    block.hashPoSData = pos::ComputePoSDataHash(block.posExtension);
    block.hash.SetNull();
    const uint256 original = block.GetHash();
    const uint256 signing_hash = pos::GetPoSHeaderSigningHash(block);

    block.posExtension.authorization.signature[1] ^= 1;
    block.hashPoSData = pos::ComputePoSDataHash(block.posExtension);
    block.hash.SetNull();
    BOOST_CHECK(block.GetHash() == original);
    BOOST_CHECK(pos::GetPoSHeaderSigningHash(block) == signing_hash);
    block.posExtension.authorization.parent_randomness = uint256S("aa");
    block.hashPoSData = pos::ComputePoSDataHash(block.posExtension);
    block.hash.SetNull();
    BOOST_CHECK(block.GetHash() != original);
}

BOOST_AUTO_TEST_CASE(valid_signature_variants_have_one_candidate_id)
{
    CBlock first;
    first.nVersion = 2 | pos::BLOCK_VERSION_POS;
    first.posExtension = MakeExtension();
    unsigned char secret[32]{};
    secret[31] = 3;
    auto& proof = first.posExtension.stake_proof;
    auto& authorization = first.posExtension.authorization;
    BOOST_REQUIRE(pos::GetSchnorrPublicKey(secret, proof.signing_public_key));
    authorization.stake_proof_hash = pos::GetTaggedHash(pos::HashDomain::STAKE_PROOF, proof);
    unsigned char auxiliary[32]{};
    unsigned char public_key[32];
    BOOST_REQUIRE(pos::SignSchnorr(secret, pos::GetBlockSigningHash(authorization),
                                   auxiliary, authorization.signature, public_key));
    first.hashPoSData = pos::ComputePoSDataHash(first.posExtension);
    CBlock second = first;
    auxiliary[0] = 1;
    auto& variant = second.posExtension.authorization;
    BOOST_REQUIRE(pos::SignSchnorr(secret, pos::GetBlockSigningHash(variant),
                                   auxiliary, variant.signature, public_key));
    BOOST_CHECK(!std::equal(std::begin(authorization.signature),
                            std::end(authorization.signature), variant.signature));
    BOOST_CHECK(pos::VerifySchnorr(public_key, pos::GetBlockSigningHash(authorization),
                                   authorization.signature));
    BOOST_CHECK(pos::VerifySchnorr(public_key, pos::GetBlockSigningHash(variant), variant.signature));
    second.hashPoSData = pos::ComputePoSDataHash(second.posExtension);
    BOOST_CHECK(first.GetHash() == second.GetHash());

    // Identity serialization is exactly the normal extension encoding with
    // this one signature zeroed, including all CompactSize boundaries.
    for (size_t count : {size_t{0}, size_t{252}, size_t{253}, size_t{1024}}) {
        auto extension = first.posExtension;
        extension.votes.resize(count);
        extension.block_evidence.resize(pos::MAX_EVIDENCE_PER_BLOCK);
        auto reference = extension;
        std::fill(std::begin(reference.authorization.signature),
                  std::end(reference.authorization.signature), 0);
        BOOST_CHECK(pos::ComputePoSDataHash(extension) ==
                    pos::GetTaggedHash(pos::HashDomain::POS_DATA, reference));
        const uint256 original = pos::ComputePoSDataHash(extension);
        extension.stake_proof.vrf_proof[0] ^= 1;
        BOOST_CHECK(pos::ComputePoSDataHash(extension) != original);
        extension = reference;
        extension.block_evidence[0].first.candidate_header_hash = uint256S("abcd");
        BOOST_CHECK(pos::ComputePoSDataHash(extension) != original);
    }
}
BOOST_AUTO_TEST_CASE(reject_vote_count_before_allocation)
{
    const pos::BlockExtension expected = MakeExtension();
    CDataStream stream(SER_NETWORK, 0);
    stream << expected.version << expected.stake_proof << expected.authorization;
    WriteCompactSize(stream, pos::MAX_VOTES_PER_BLOCK + 1);

    pos::BlockExtension decoded;
    BOOST_CHECK_THROW(stream >> decoded, std::ios_base::failure);
    BOOST_CHECK(decoded.votes.empty());
}

BOOST_AUTO_TEST_CASE(hybrid_identity_excludes_all_signature_randomness)
{
    pos::BlockExtension extension = MakeExtension();
    extension.version = pos::HYBRID_POS_OBJECT_VERSION;
    extension.stake_proof.version = pos::PUBLIC_STAKE_PROOF_VERSION;
    std::fill(std::begin(extension.stake_proof.vrf_public_key), std::end(extension.stake_proof.vrf_public_key), 0);
    std::fill(std::begin(extension.stake_proof.vrf_proof), std::end(extension.stake_proof.vrf_proof), 0);
    auto& authorization = extension.authorization;
    authorization.version = extension.version;
    authorization.pq_public_key.assign(pos::MLDSA44_PUBLIC_KEY_SIZE, 1);
    authorization.pq_signature.assign(pos::MLDSA44_SIGNATURE_SIZE, 2);
    authorization.stake_proof_hash = pos::GetTaggedHash(pos::HashDomain::STAKE_PROOF, extension.stake_proof);
    pos::CheckpointVote vote;
    vote.version = extension.version;
    vote.bond_outpoint = extension.stake_proof.bond_outpoint;
    vote.pq_public_key = authorization.pq_public_key;
    vote.pq_signature = authorization.pq_signature;
    extension.votes.push_back(vote);
    pos::BlockEquivocationEvidence evidence;
    evidence.version = extension.version;
    evidence.first = evidence.second = authorization;
    extension.block_evidence.push_back(evidence);
    const uint256 original = pos::ComputePoSDataHash(extension);
    const auto vote_root = pos::ComputeVoteRoot(extension.votes);
    const auto evidence_root = pos::ComputeEvidenceRoot(extension.block_evidence, {});
    authorization.signature[0] ^= 1;
    authorization.pq_signature[0] ^= 1;
    extension.votes[0].signature[0] ^= 1;
    extension.votes[0].pq_signature[0] ^= 1;
    extension.block_evidence[0].first.signature[0] ^= 1;
    extension.block_evidence[0].second.pq_signature[0] ^= 1;
    BOOST_CHECK(pos::ComputePoSDataHash(extension) == original);
    BOOST_CHECK(pos::ComputeVoteRoot(extension.votes) == vote_root);
    BOOST_CHECK(pos::ComputeEvidenceRoot(extension.block_evidence, {}) == evidence_root);
    ++extension.votes[0].head_slot;
    BOOST_CHECK(pos::ComputePoSDataHash(extension) != original);
    BOOST_CHECK(pos::ComputeVoteRoot(extension.votes) != vote_root);
    auto commitment = pos::GetBlockCommitment(extension);
    pos::BlockCommitment decoded;
    BOOST_REQUIRE(pos::ParseBlockCommitmentScript(pos::GetBlockCommitmentScript(commitment), decoded));
    BOOST_CHECK_EQUAL(decoded.version, extension.version);
    CDataStream stream(SER_NETWORK, 0);
    stream << extension.version << extension.stake_proof << authorization;
    WriteCompactSize(stream, pos::MAX_HYBRID_VOTES_PER_BLOCK + 1);
    pos::BlockExtension rejected;
    BOOST_CHECK_THROW(stream >> rejected, std::ios_base::failure);
    BOOST_CHECK(rejected.votes.empty());
}

BOOST_AUTO_TEST_CASE(reject_combined_evidence_count)
{
    const pos::BlockExtension expected = MakeExtension();
    CDataStream stream(SER_NETWORK, 0);
    stream << expected.version << expected.stake_proof << expected.authorization;
    WriteCompactSize(stream, 0);
    WriteCompactSize(stream, pos::MAX_EVIDENCE_PER_BLOCK);
    for (uint32_t i = 0; i < pos::MAX_EVIDENCE_PER_BLOCK; ++i) {
        stream << pos::BlockEquivocationEvidence();
    }
    WriteCompactSize(stream, 1);

    pos::BlockExtension decoded;
    BOOST_CHECK_THROW(stream >> decoded, std::ios_base::failure);
    BOOST_CHECK_EQUAL(decoded.block_evidence.size(), pos::MAX_EVIDENCE_PER_BLOCK);
    BOOST_CHECK(decoded.vote_evidence.empty());
}

BOOST_AUTO_TEST_CASE(mixed_evidence_uses_one_fixed_budget)
{
    BOOST_CHECK_EQUAL(pos::MAX_VOTES_PER_BLOCK, 1024U);
    BOOST_CHECK_EQUAL(pos::MAX_EVIDENCE_PER_BLOCK, 16U);
    for (size_t vote_count = 0; vote_count <= pos::MAX_EVIDENCE_PER_BLOCK; ++vote_count) {
        pos::BlockExtension extension = MakeExtension();
        extension.vote_evidence.resize(vote_count);
        extension.block_evidence.resize(pos::RemainingEvidenceBudget(vote_count));
        BOOST_CHECK_EQUAL(extension.vote_evidence.size() + extension.block_evidence.size(), 16U);
        CDataStream stream(SER_NETWORK, 0);
        stream << extension;
        pos::BlockExtension decoded;
        BOOST_CHECK_NO_THROW(stream >> decoded);
        BOOST_CHECK_EQUAL(decoded.vote_evidence.size(), vote_count);
        extension.vote_evidence.emplace_back();
        CDataStream over_limit(SER_NETWORK, 0);
        over_limit << extension;
        BOOST_CHECK_THROW(over_limit >> decoded, std::ios_base::failure);
    }
    BOOST_CHECK_EQUAL(pos::RemainingEvidenceBudget(17), 0U);
}

BOOST_AUTO_TEST_CASE(reject_mismatched_authorization)
{
    pos::BlockExtension extension = MakeExtension();
    extension.authorization.slot++;
    BOOST_CHECK(pos::CheckStructure(extension) == pos::StructureError::INVALID_AUTHORIZATION);

    extension = MakeExtension();
    extension.authorization.stake_proof_hash = uint256S("09");
    BOOST_CHECK(pos::CheckStructure(extension) == pos::StructureError::INVALID_AUTHORIZATION);
}

BOOST_AUTO_TEST_SUITE_END()

namespace {

struct PoSAssemblerTestingSetup : RegTestingSetup {
    std::unique_ptr<CChainParams> params{CreateChainParams(CBaseChainParams::REGTEST)};
    CBlockIndex* original_tip{chainActive.Tip()};
    const uint256 replacement_hash{uint256S("02")};
    CBlockIndex replacement;
    uint32_t block_time;
    unsigned char secret[32]{};
    pos::StakeProof proof;
    pos::experimental::MLDSA44Key pq_key;
    pos::BondRecord bond;

    PoSAssemblerTestingSetup()
    {
        params->UpdatePoSActivationHeight(1);
        block_time = static_cast<uint32_t>(GetAdjustedTime() / 30 * 30);
        replacement.pprev = original_tip;
        replacement.nHeight = original_tip->nHeight + 1;
        replacement.nTime = block_time;
        replacement.nVersion = 2 | pos::BLOCK_VERSION_POS;
        replacement.phashBlock = &replacement_hash;
        replacement.BuildSkip();
        secret[31] = 3;
        proof = pos_block_tests::MakeExtension().stake_proof;
        proof.version = pos::PUBLIC_STAKE_PROOF_VERSION;
        std::fill(std::begin(proof.vrf_public_key), std::end(proof.vrf_public_key), 0);
        std::fill(std::begin(proof.vrf_proof), std::end(proof.vrf_proof), 0);
        BOOST_REQUIRE(pos::GetSchnorrPublicKey(secret, proof.signing_public_key));
        BOOST_REQUIRE(pq_key.MakeNewKey());
        std::vector<unsigned char> public_key;
        BOOST_REQUIRE(pq_key.GetPublicKey(public_key));
        bond.data.version = pos::HYBRID_POS_OBJECT_VERSION;
        bond.data.pq_signing_key_id = bond.data.pq_reward_key_id = bond.data.pq_withdrawal_key_id =
            pos::experimental::GetMLDSA44KeyId(public_key);
    }

    ~PoSAssemblerTestingSetup()
    {
        LOCK(cs_main);
        chainActive.SetTip(original_tip);
    }
};

} // namespace

BOOST_FIXTURE_TEST_SUITE(pos_assembler_tests, PoSAssemblerTestingSetup)

BOOST_AUTO_TEST_CASE(default_limits_expand_for_pos_and_respect_explicit_weight)
{
    LOCK2(cs_main, mempool.cs);
    mempool.clear();
    TestMemPoolEntryHelper entry;
    for (uint32_t i = 0; i < 2000; ++i) {
        CMutableTransaction tx;
        tx.nTime = block_time;
        tx.vin.emplace_back(COutPoint(uint256S("1234"), i));
        tx.vout.emplace_back(1, CScript() << std::vector<unsigned char>(4000, 0));
        mempool.addUnchecked(tx.GetHash(), entry.Fee(COIN).SigOpsCost(200).FromTx(tx));
    }
    params->UpdatePoSActivationHeight(100);
    chainActive.SetTip(original_tip);
    // Synthetic inputs stop validation after assembly; inspect the selected budget.
    BOOST_CHECK_THROW(BlockAssembler(*params).CreateNewBlock(CScript() << OP_TRUE), std::runtime_error);
    BOOST_CHECK(nLastBlockWeight <= MAX_BLOCK_WEIGHT - 4000);
    BOOST_CHECK(nLastBlockTx < 400);

    params->UpdatePoSActivationHeight(1);
    chainActive.SetTip(&replacement);
    for (const size_t configured : {size_t{0}, size_t{2000000}}) {
        BlockAssembler::Options options;
        options.nBlockMaxWeight = configured;
        bool reached = false;
        BOOST_CHECK(!BlockAssembler(*params, options).CreateNewPoSBlock(
            proof, bond, secret, block_time + 30, replacement.GetBlockHash(),
            [&](const pos::BlockAuthorization&) {
                reached = true;
                if (configured == 0) {
                    BOOST_CHECK(nLastBlockWeight > 30000000);
                    BOOST_CHECK(nLastBlockWeight <= MAX_POS_BLOCK_WEIGHT - 4000);
                    BOOST_CHECK(nLastBlockTx > 1500);
                } else {
                    BOOST_CHECK(nLastBlockWeight <= configured);
                }
                return false;
            }, {}, {}, {}, &pq_key));
        BOOST_CHECK(reached);
    }
    mempool.clear();
}

BOOST_AUTO_TEST_CASE(discard_proof_when_parent_advances)
{
    LOCK(cs_main);
    const uint256 selected_parent = original_tip->GetBlockHash();
    chainActive.SetTip(&replacement);
    std::unique_ptr<CBlockTemplate> block_template;

    // The arriving parent occupies the slot selected by the staking worker.
    BOOST_CHECK_NO_THROW(block_template = BlockAssembler(*params).CreateNewPoSBlock(
        proof, pos::BondRecord(), secret, block_time,
        selected_parent, [](const pos::BlockAuthorization&) { return true; }));
    BOOST_CHECK(!block_template);

    // A later slot must not silently reuse proof/votes from a stale parent.
    BOOST_CHECK_NO_THROW(block_template = BlockAssembler(*params).CreateNewPoSBlock(
        proof, pos::BondRecord(), secret, block_time + 30,
        selected_parent, [](const pos::BlockAuthorization&) { return true; }));
    BOOST_CHECK(!block_template);
}

BOOST_AUTO_TEST_CASE(discard_proof_when_parent_replaced_at_same_height)
{
    LOCK(cs_main);
    replacement.nTime = block_time - 30;
    chainActive.SetTip(&replacement);
    const uint256 selected_parent = replacement.GetBlockHash();
    const uint256 competing_hash = uint256S("03");
    CBlockIndex competing = replacement;
    competing.phashBlock = &competing_hash;
    chainActive.SetTip(&competing);
    std::unique_ptr<CBlockTemplate> block_template;

    BOOST_CHECK_NO_THROW(block_template = BlockAssembler(*params).CreateNewPoSBlock(
        proof, pos::BondRecord(), secret, block_time,
        selected_parent, [](const pos::BlockAuthorization&) { return true; }));
    BOOST_CHECK(!block_template);
    chainActive.SetTip(&replacement);
}

BOOST_AUTO_TEST_CASE(discard_nonadvancing_slot_with_current_parent)
{
    LOCK(cs_main);
    chainActive.SetTip(&replacement);

    for (const uint32_t timestamp : {block_time - 30, block_time}) {
        std::unique_ptr<CBlockTemplate> block_template;
        BOOST_CHECK_NO_THROW(block_template = BlockAssembler(*params).CreateNewPoSBlock(
            proof, pos::BondRecord(), secret, timestamp,
            replacement.GetBlockHash(), [](const pos::BlockAuthorization&) { return true; }));
        BOOST_CHECK(!block_template);
    }
}

BOOST_AUTO_TEST_CASE(current_parent_and_advancing_slot_still_validate)
{
    LOCK(cs_main);
    chainActive.SetTip(&replacement);

    // A matching parent is not enough to bypass validation of this dummy proof.
    BOOST_CHECK_THROW(BlockAssembler(*params).CreateNewPoSBlock(
        proof, bond, secret, block_time + 30,
        replacement.GetBlockHash(), [](const pos::BlockAuthorization&) { return true; },
        {}, {}, {}, &pq_key), std::runtime_error);
}

BOOST_AUTO_TEST_CASE(reserve_attachment_weight_before_transaction_selection)
{
    LOCK2(cs_main, mempool.cs);
    chainActive.SetTip(&replacement);
    mempool.clear();
    TestMemPoolEntryHelper entry;
    for (uint32_t i = 0; i < 600; ++i) {
        CMutableTransaction tx;
        tx.nTime = block_time;
        tx.vin.emplace_back(COutPoint(uint256S("1234"), i));
        tx.vout.emplace_back(1, CScript() << std::vector<unsigned char>(1000, 0));
        mempool.addUnchecked(tx.GetHash(), entry.Fee(COIN).FromTx(tx));
    }
    BlockAssembler::Options options;
    options.nBlockMaxWeight = 2000000;
    uint64_t empty_count = 0;
    for (const bool attachments : {false, true}) {
        std::vector<pos::CheckpointVote> votes;
        std::vector<pos::BlockEquivocationEvidence> evidence;
        if (attachments) {
            pos::CheckpointVote vote;
            vote.version = pos::HYBRID_POS_OBJECT_VERSION;
            vote.pq_public_key.resize(pos::MLDSA44_PUBLIC_KEY_SIZE);
            vote.pq_signature.resize(pos::MLDSA44_SIGNATURE_SIZE);
            votes.resize(64, vote);
            pos::BlockEquivocationEvidence proof;
            proof.version = proof.first.version = proof.second.version = pos::HYBRID_POS_OBJECT_VERSION;
            proof.first.pq_public_key = proof.second.pq_public_key = vote.pq_public_key;
            proof.first.pq_signature = proof.second.pq_signature = vote.pq_signature;
            evidence.resize(pos::MAX_EVIDENCE_PER_BLOCK, proof);
        }
        bool reached_signing = false;
        // Stop before signing/validation: these are assembly-only fixtures.
        auto block_template = BlockAssembler(*params, options).CreateNewPoSBlock(
            proof, bond, secret, block_time + 30,
            replacement.GetBlockHash(), [&](const pos::BlockAuthorization&) {
                reached_signing = true;
                BOOST_CHECK(nLastBlockWeight <= options.nBlockMaxWeight);
                BOOST_CHECK(nLastBlockWeight > options.nBlockMaxWeight - 10000);
                return false;
            }, votes, evidence, {}, &pq_key);
        BOOST_CHECK(reached_signing);
        BOOST_CHECK(!block_template);
        if (!attachments) empty_count = nLastBlockTx;
        else BOOST_CHECK(nLastBlockTx < empty_count);
    }
    options.nBlockMaxWeight = 4000;
    bool reached_signing = false;
    auto block_template = BlockAssembler(*params, options).CreateNewPoSBlock(
        proof, pos::BondRecord(), secret, block_time + 30,
        replacement.GetBlockHash(), [&](const pos::BlockAuthorization&) {
            reached_signing = true;
            return false;
        }, std::vector<pos::CheckpointVote>(pos::MAX_VOTES_PER_BLOCK));
    BOOST_CHECK(!reached_signing);
    BOOST_CHECK(!block_template);
    mempool.clear();
}

BOOST_AUTO_TEST_CASE(reserve_hybrid_attachment_weight_before_transaction_selection)
{
    if (!pos::experimental::MLDSA44Available()) return;
    LOCK2(cs_main, mempool.cs);
    chainActive.SetTip(&replacement);
    mempool.clear();
    TestMemPoolEntryHelper entry;
    for (uint32_t i = 0; i < 700; ++i) {
        CMutableTransaction tx;
        tx.nTime = block_time;
        tx.vin.emplace_back(COutPoint(uint256S("1234"), i));
        tx.vout.emplace_back(1, CScript() << std::vector<unsigned char>(1000, 0));
        mempool.addUnchecked(tx.GetHash(), entry.Fee(COIN).FromTx(tx));
    }
    pos::experimental::MLDSA44Key key;
    BOOST_REQUIRE(key.MakeNewKey());
    std::vector<unsigned char> public_key;
    BOOST_REQUIRE(key.GetPublicKey(public_key));
    pos::BondRecord bond;
    bond.data.version = 2;
    bond.data.pq_signing_key_id = pos::experimental::GetMLDSA44KeyId(public_key);
    bond.data.pq_reward_key_id = bond.data.pq_signing_key_id;
    bond.data.pq_withdrawal_key_id = bond.data.pq_signing_key_id;
    pos::CheckpointVote vote;
    vote.version = 2;
    vote.pq_public_key = public_key;
    vote.pq_signature.resize(pos::MLDSA44_SIGNATURE_SIZE);
    pos::BlockEquivocationEvidence evidence;
    evidence.version = evidence.first.version = evidence.second.version = 2;
    evidence.first.pq_public_key = evidence.second.pq_public_key = public_key;
    evidence.first.pq_signature.resize(pos::MLDSA44_SIGNATURE_SIZE);
    evidence.second.pq_signature.resize(pos::MLDSA44_SIGNATURE_SIZE);
    const std::vector<pos::CheckpointVote> votes(pos::MAX_HYBRID_VOTES_PER_BLOCK, vote);
    const std::vector<pos::BlockEquivocationEvidence> proofs(pos::MAX_EVIDENCE_PER_BLOCK, evidence);
    BlockAssembler::Options options;
    options.nBlockMaxWeight = 3996000;
    bool reached = false;
    // Assembly-only fixture: stop before signing these synthetic attachments.
    BOOST_CHECK(!BlockAssembler(*params, options).CreateNewPoSBlock(
        proof, bond, secret, block_time + 30, replacement.GetBlockHash(),
        [&](const pos::BlockAuthorization& authorization) {
            reached = true;
            BOOST_CHECK_EQUAL(authorization.version, 2);
            BOOST_CHECK_EQUAL(authorization.pq_public_key.size(), 1312U);
            BOOST_CHECK_EQUAL(authorization.pq_signature.size(), 2420U);
            BOOST_CHECK(nLastBlockWeight <= options.nBlockMaxWeight);
            BOOST_CHECK(nLastBlockWeight > options.nBlockMaxWeight - 10000);
            return false;
        }, votes, proofs, {}, &key));
    BOOST_CHECK(reached);
    reached = false;
    options.nBlockMaxWeight = 2000000;
    BOOST_CHECK(!BlockAssembler(*params, options).CreateNewPoSBlock(
        proof, bond, secret, block_time + 30, replacement.GetBlockHash(),
        [&](const pos::BlockAuthorization&) { reached = true; return false; }, votes, proofs, {}, &key));
    BOOST_CHECK(!reached);
    mempool.clear();
}

BOOST_AUTO_TEST_CASE(rejected_candidate_does_not_allocate_index_or_block_data)
{
    CBlock block;
    block.nVersion = 2 | pos::BLOCK_VERSION_POS;
    block.hashPrevBlock = original_tip->GetBlockHash();
    block.nTime = block_time;
    block.nBits = 0;
    block.nNonce = 0;
    block.posExtension = pos_block_tests::MakeExtension();
    pos::SlotInfo slot;
    BOOST_REQUIRE(pos::GetSlotInfo(original_tip->nTime, block_time,
                                   params->GetConsensus(), slot));
    block.posExtension.stake_proof.slot = slot.global_slot;
    std::copy(proof.signing_public_key,
              proof.signing_public_key + pos::SCHNORR_PUBLIC_KEY_SIZE,
              block.posExtension.stake_proof.signing_public_key);
    CMutableTransaction reward;
    reward.nVersion = CTransaction::POS_REPLAY_PROTECTED_VERSION;
    reward.nTime = block_time;
    reward.vin.resize(1);
    reward.vin[0].prevout.SetNull();
    reward.vin[0].scriptSig = CScript() << 1 << OP_0;
    reward.vout.emplace_back(0, CScript() << OP_TRUE);
    reward.vout.emplace_back(0, pos::GetBlockCommitmentScript(
        pos::GetBlockCommitment(block.posExtension)));
    block.vtx.push_back(MakeTransactionRef(reward));
    block.hashMerkleRoot = BlockMerkleRoot(block);
    auto& authorization = block.posExtension.authorization;
    authorization.network_id = params->GetConsensus().nPoSNetworkId;
    authorization.parent_block_root = block.hashPrevBlock;
    authorization.slot = slot.global_slot;
    authorization.candidate_header_hash = pos::GetPoSHeaderSigningHash(block);
    authorization.stake_proof_hash = pos::GetTaggedHash(
        pos::HashDomain::STAKE_PROOF, block.posExtension.stake_proof);
    authorization.fee_reward_transaction_hash = reward.GetHash();
    pos_block_tests::SignHybridExtension(block.posExtension, params->GetConsensus().nPoSNetworkId);
    block.hashPoSData = pos::ComputePoSDataHash(block.posExtension);
    CValidationState state;
    BOOST_REQUIRE(CheckBlock(block, state, params->GetConsensus()));
    const size_t index_size = mapBlockIndex.size();
    const auto file_size = GetBlockFileInfo(0)->nSize;
    // The isolated fixture has no stake history. Full authentication must
    // fail before this structurally well-formed candidate is persisted.
    BOOST_CHECK(!ProcessNewBlock(*params, std::make_shared<const CBlock>(block), true, nullptr));
    BOOST_CHECK_EQUAL(mapBlockIndex.size(), index_size);
    BOOST_CHECK(LookupBlockIndex(block.GetHash()) == nullptr);
    BOOST_CHECK_EQUAL(GetBlockFileInfo(0)->nSize, file_size);
}

BOOST_AUTO_TEST_SUITE_END()
