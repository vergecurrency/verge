// Copyright (c) 2026 The Verge Core developers
// Distributed under the MIT software license, see the accompanying file COPYING.

#include <wallet/mnemonic.h>
#include <wallet/test/wallet_test_fixture.h>
#include <wallet/wallet.h>
#include <chainparams.h>
#include <key_io.h>
#include <pos/pqcrypto.h>
#include <script/pq.h>
#include <streams.h>
#include <util/strencodings.h>

#include <boost/test/unit_test.hpp>

#include <algorithm>

namespace {
SecureString PublicMnemonic()
{
    SecureString mnemonic;
    for (int i = 0; i < 17; ++i) mnemonic += "abandon ";
    mnemonic += "agent";
    return mnemonic;
}
std::string Hex(const CKeyingMaterial& bytes) { return HexStr(bytes.begin(), bytes.end()); }
}

BOOST_FIXTURE_TEST_SUITE(mnemonic_tests, WalletTestingSetup)

BOOST_AUTO_TEST_CASE(bip39_generation_checksum_and_limits)
{
    std::string error;
    CKeyingMaterial seed;
    BOOST_REQUIRE(wallet_mnemonic::MnemonicToSeed(PublicMnemonic(), seed, error));
    BOOST_CHECK_EQUAL(Hex(seed), "4975bb3d1faf5308c86a30893ee903a976296609db223fd717e227da5a813a34dc1428b71c84a787fc51f3b9f9dc28e9459f48c08bd9578e9d1b170f2d7ea506");
    SecureString first, second;
    BOOST_REQUIRE(wallet_mnemonic::CreateMnemonic(first));
    BOOST_REQUIRE(wallet_mnemonic::CreateMnemonic(second));
    BOOST_CHECK(first != second);
    BOOST_CHECK_EQUAL(std::count(first.begin(), first.end(), ' '), 23);
    BOOST_REQUIRE(wallet_mnemonic::MnemonicToSeed(first, seed, error));
    const auto valid = seed;
    BOOST_REQUIRE(wallet_mnemonic::MnemonicToSeed(SecureString(" \t") + first + SecureString("\n"), seed, error));
    BOOST_CHECK(seed == valid);
    SecureString invalid;
    for (int i = 0; i < 18; ++i) invalid += i == 0 ? "abandon" : " abandon";
    BOOST_CHECK(!wallet_mnemonic::MnemonicToSeed(invalid, seed, error));
    BOOST_CHECK(seed.empty());
    BOOST_CHECK(!wallet_mnemonic::MnemonicToSeed(SecureString("not a recovery phrase"), seed, error));
    BOOST_CHECK(!wallet_mnemonic::MnemonicToSeed(SecureString(4097, 'a'), seed, error));
    auto nul_word = PublicMnemonic();
    nul_word[2] = '\0';
    BOOST_CHECK(!wallet_mnemonic::MnemonicToSeed(nul_word, seed, error));
}

BOOST_AUTO_TEST_CASE(android_pq_derivation_vectors)
{
    struct Vector { const char* network; uint32_t account, branch, index; const char* account_seed; const char* key_seed; };
    const Vector vectors[] = {
        {"main", 0, 0, 0, "aa1319895ec6cee730bfca48e07df359df8e8a861b9f8e488f7706cc5063c08f5e46bce8237274fe7e073be8b1ac8fcb82e1da90f10226d861040bb4b546ac02", "7aec92b0534e2e6e8afa0d81fd01bee490c01eca12184ac8bc973a1ea7ba5553"},
        {"main", 0, 1, 0, "aa1319895ec6cee730bfca48e07df359df8e8a861b9f8e488f7706cc5063c08f5e46bce8237274fe7e073be8b1ac8fcb82e1da90f10226d861040bb4b546ac02", "3fc72fc27d5c333783d277284691b3d53bcc73223f7d53e3fff9323b96423f1c"},
        {"main", 1, 0, 19, "339072a5584f460bf9de2a3a80d618f20ff5e672c181d635370a531a130e07da1a933faffb64d03435e0db75fbd7d7cfcbc24985004f7898195ad3ce55c0146e", "e63796bd6a2610297e0e4ae9ea6de6abf2e1b00b995184dc643cee833e47e4d3"},
        {"test", 0, 0, 0, "b11d670d0c6083b9d17bd2af96a496d0a84b245f740dc5f39ff77b57e064a2557320d131ecdfdea4635226abdc1f0fdd8aa6444c38a895c5b54db533e7aa036a", "45ee2518c9c187bf7a4d7bc470156eb41da9798ffdbd8229aec8b3ae34211ccb"},
        {"test", 0, 1, 0, "b11d670d0c6083b9d17bd2af96a496d0a84b245f740dc5f39ff77b57e064a2557320d131ecdfdea4635226abdc1f0fdd8aa6444c38a895c5b54db533e7aa036a", "a18f2be23374778a39332a3208cba936060ad269f8955a7a735838cf9abc9571"},
        {"test", 1, 0, 19, "9956bace1eb16cd9c247d2f664808026208e6e85ead5c97dc6bfe5282bfd33aac9ff07b3d3c6bda1d0c10b33a280495cad2c13e926e80c56e408b9d7170abda8", "027f0f18f215301b178bf00dd8daea3e4dd0affc25a1247d0004d3dcafcba8c7"},
        {"regtest", 0, 0, 0, "cacea3db66b6b7b9005a2e598cd6ee6f55aaf2a38aeb04aa561bd8f987721d4d12b2a0c041abdc92c97238a6c004cb0b0ed7b8a847eceb4a76b61fb82c02fc2a", "84df3f39ef5e2ee29ba175a7f44d565e5df34a26af1e233834ebe54e53466373"},
        {"regtest", 0, 1, 0, "cacea3db66b6b7b9005a2e598cd6ee6f55aaf2a38aeb04aa561bd8f987721d4d12b2a0c041abdc92c97238a6c004cb0b0ed7b8a847eceb4a76b61fb82c02fc2a", "2749a0c0b9d9a5804fce1cd0d7fe594284c0f8a15a351009ae3aa5d992f96dc2"},
        {"regtest", 1, 0, 19, "f84f549e5939f839cdb6fa1e08e1214eb7e2e6a1ca2de09430338ea70047f965dea6e6a80e9d88147db5be8c070259adc76eeb0c95b6f583a123da0521e18c11", "c5270e2224a962b4e3b80612e02042297b4510ccf44c8ba383302a4cb9146fb3"},
    };
    std::string error;
    CKeyingMaterial seed, account, key;
    // Shared public Android HKDF fixtures; these exercise the profile independently of mnemonic import.
    const auto fixture_seed = ParseHex("035895f2f481b1b0f01fcf8c289c794660b289981a78f8106447707fdd9666ca06da5a9a565181599b79f53b844d8a71dd9f439c52a3d7b3e8a79c906ac845fa");
    seed.assign(fixture_seed.begin(), fixture_seed.end());
    for (const auto& vector : vectors) {
        const auto params = CreateChainParams(vector.network);
        BOOST_REQUIRE(wallet_mnemonic::DerivePQAccountSeed(seed, *params, vector.account, account));
        BOOST_CHECK_EQUAL(Hex(account), vector.account_seed);
        BOOST_REQUIRE(wallet_mnemonic::DerivePQKeySeed(account, vector.branch, vector.index, key));
        BOOST_CHECK_EQUAL(Hex(key), vector.key_seed);
    }
    BOOST_CHECK(!wallet_mnemonic::DerivePQAccountSeed(CKeyingMaterial(32), Params(), 0, account));
    BOOST_CHECK(!wallet_mnemonic::DerivePQAccountSeed(seed, Params(), 0x80000000, account));
    BOOST_CHECK(!wallet_mnemonic::DerivePQKeySeed(CKeyingMaterial(64), 2, 0, key));
    BOOST_CHECK(!wallet_mnemonic::DerivePQKeySeed(CKeyingMaterial(64), 0, 0x80000000, key));
}

BOOST_AUTO_TEST_CASE(unsupported_mnemonic_formats_are_rejected)
{
    std::string error;
    CKeyingMaterial seed;
    auto phrase = PublicMnemonic();
    phrase[0] = 'A';
    BOOST_CHECK(!wallet_mnemonic::MnemonicToSeed(phrase, seed, error));
    phrase = PublicMnemonic();
    phrase.replace(0, 1, "\xc3\xa9");
    BOOST_CHECK(!wallet_mnemonic::MnemonicToSeed(phrase, seed, error));
    SecureString twelve;
    for (int i = 0; i < 11; ++i) twelve += "abandon ";
    twelve += "about";
    BOOST_CHECK(!wallet_mnemonic::MnemonicToSeed(twelve, seed, error));
}

BOOST_AUTO_TEST_CASE(android_empty_passphrase_addresses)
{
    if (!pos::experimental::MLDSA44Available()) return;
    struct RestoreParams {
        const std::string network{Params().NetworkIDString()};
        ~RestoreParams() { SelectParams(network); }
    } restore_params;
    struct Vector { const char* network; uint32_t account, branch; const char* legacy; const char* pq; };
    // Generated independently by vergexvr from the public 18-word fixture, without a passphrase.
    const Vector vectors[] = {
        {"main", 0, 0, "DFU1CZYRG1LFKzdfGWVaLZoH55J2j2z9BP", "vergeqx173qeqlqp23mhvy23jqygzs8j3z958ps5nu57u4le09vjveeqqyms93hn25"},
        {"main", 0, 1, "DSsAv9XMiokUd2fSphhKg2RxtgrbmeLbce", "vergeqx1wue5jekkggvew30tmc0vnwhgnjw9xf85ww463e7gruavsr28y6usd7gv5r"},
        {"main", 1, 0, "DAGdsyEo2AqopwLL6XjSnWc3NzAWikNSqy", "vergeqx18zr8j4zt4efcyyele8j94r9ts0wyfrfl35shxdcmq0c260u5physypk949"},
        {"main", 1, 1, "DM2r14vgBipwZTcdXNK6rEvq47W7w8NduM", "vergeqx1q886ytzxcwnspxw7sys45q8jedd8l36u3km07snadu904ysfa5esppedsp"},
        {"test", 0, 0, "oczsQPm3QyJbuCMPx2nJXb4SQQEdR5gM6N", "vergeqxtest19paj35pjs9xyzfx9h2r9e654vvhzxku4a36c3q5pleky53ralkgqdlah0g"},
        {"test", 0, 1, "oYLBfA2pGhAHf7iU3SbYrHJj5FL9wqoDAQ", "vergeqxtest10rmdlek5e64esd8n492xmcm5nkd092dnm5lsn8sx5wwrcukfffvsf3y9wr"},
        {"test", 1, 0, "oRnyyjdjTmExwtWwnzkXJjQKXSxU4rLUcQ", "vergeqxtest180pg6v9e4x5g9z7zy7dxg4ma6jj465ylhdqv6cfscawfmyct0fgqpksdgt"},
        {"test", 1, 1, "oKfNgmR81t4z5pqgspJodSAs3JRrJhmRn8", "vergeqxtest1hxgp9s3uemdmzg7n7s95t5z9jllgdn0kk90q5369j83c9hs2jzjsn875vm"},
        {"regtest", 0, 0, "n1eTTxZtaFT6dTo3rMT2b5yHtPCraewKQR", "vergeqxreg1crrdf9rw5gcg0q3qd75tg34va5lxmjjzn7mfqup5w3h79a2u86as80j7g4"},
        {"regtest", 0, 1, "mvymiiqfRyJnPPA7wmGGunDaZEJP6Wphs5", "vergeqxreg1hx8zquvr8xlypqhazx94q3zh2v3e5l0p7apnq92rs32kpx66ue2sjtu7kj"},
        {"regtest", 1, 0, "mpSa3JSad3PTg9xbhKRFNEKB1RvhDefv5a", "vergeqxreg10gda7c7wt4djgmw0ndjhnkq4ycjr86mydraqhdrgeu5zg794mfws9mtqfp"},
        {"regtest", 1, 1, "miJxkLDyBADUp6HLn8yXgw5iXHQ5RP2DJy", "vergeqxreg1f4g59py5g3sj27xfy2jhr04m0z9hmyk5z02n67r95l6x28cw75fqdjvn0x"},
    };
    for (const auto& vector : vectors) {
        SelectParams(vector.network);
        wallet_mnemonic::ImportOptions options;
        options.account = vector.account;
        options.branch = vector.branch;
        options.last = 0;
        std::vector<wallet_mnemonic::DerivedKey> keys;
        std::string error;
        BOOST_REQUIRE(wallet_mnemonic::DeriveKeys(PublicMnemonic(), Params(), options, keys, error));
        BOOST_REQUIRE_EQUAL(keys.size(), 2U);
        BOOST_CHECK_EQUAL(EncodeDestination(keys[0].Destination()), vector.legacy);
        BOOST_CHECK_EQUAL(EncodeDestination(keys[1].Destination()), vector.pq);
    }
}

BOOST_AUTO_TEST_CASE(import_both_families_idempotent_and_atomic_validation)
{
    if (!pos::experimental::MLDSA44Available()) return;
    const auto params = CreateChainParams("main");
    wallet_mnemonic::ImportOptions options;
    options.last = 2;
    std::vector<wallet_mnemonic::DerivedKey> keys;
    std::vector<bool> existing;
    std::string error;
    BOOST_REQUIRE(wallet_mnemonic::DeriveKeys(PublicMnemonic(), *params, options, keys, error));
    BOOST_REQUIRE_EQUAL(keys.size(), 12U);
    {
        LOCK(m_wallet.cs_wallet);
        BOOST_REQUIRE(m_wallet.AddWatchOnly(GetScriptForDestination(keys[0].Destination()), 1));
        BOOST_REQUIRE(m_wallet.AddWatchOnly(GetScriptForRawPubKey(keys[0].legacy_key.GetPubKey()), 1));
        BOOST_REQUIRE(m_wallet.AddWatchOnly(GetScriptForDestination(keys[1].Destination()), 1));
    }
    BOOST_REQUIRE(m_wallet.ImportMnemonicKeys(keys, existing, error));
    BOOST_CHECK(!m_wallet.HaveWatchOnly());
    BOOST_REQUIRE_EQUAL(existing.size(), keys.size());
    for (size_t i = 0; i < keys.size(); ++i) {
        BOOST_CHECK(!existing[i]);
        BOOST_CHECK(IsMine(m_wallet, keys[i].Destination()) == ISMINE_SPENDABLE);
        BOOST_CHECK_EQUAL(m_wallet.mapAddressBook[keys[i].Destination()].purpose, "receive");
        BOOST_CHECK_EQUAL(keys[i].branch, i < 6 ? 0U : 1U);
        BOOST_CHECK(keys[i].IsPQ() == bool(i % 2));
    }
    BOOST_REQUIRE(m_wallet.SetAddressBook(keys[0].Destination(), "Keep customer label", "receive"));
    BOOST_REQUIRE(m_wallet.ImportMnemonicKeys(keys, existing, error));
    for (bool already : existing) BOOST_CHECK(already);
    BOOST_CHECK_EQUAL(m_wallet.mapAddressBook[keys[0].Destination()].name, "Keep customer label");
    auto broken = keys;
    broken.back().public_key[0] ^= 1;
    BOOST_CHECK(!m_wallet.ImportMnemonicKeys(broken, existing, error));
    BOOST_CHECK(existing.empty());
    options.last = 1000;
    BOOST_CHECK(!wallet_mnemonic::DeriveKeys(PublicMnemonic(), *params, options, broken, error));
    BOOST_CHECK(broken.empty());
    options.last = 0;
    options.first = 1;
    BOOST_CHECK(!wallet_mnemonic::DeriveKeys(PublicMnemonic(), *params, options, broken, error));
    options.first = 0;
    options.account = 0x80000000;
    BOOST_CHECK(!wallet_mnemonic::DeriveKeys(PublicMnemonic(), *params, options, broken, error));
}

BOOST_AUTO_TEST_CASE(legacy_only_boundary_and_no_partial_import)
{
    wallet_mnemonic::ImportOptions options;
    options.pq = false;
    options.branch = 1;
    options.account = wallet_mnemonic::MAX_INDEX;
    options.first = options.last = wallet_mnemonic::MAX_INDEX;
    std::vector<wallet_mnemonic::DerivedKey> keys;
    std::vector<bool> existing;
    std::string error;
    BOOST_REQUIRE(wallet_mnemonic::DeriveKeys(PublicMnemonic(), Params(), options, keys, error));
    BOOST_REQUIRE_EQUAL(keys.size(), 1U);
    BOOST_CHECK(!keys[0].IsPQ());
    BOOST_CHECK_EQUAL(keys[0].index, 2147483647U);
    auto broken = keys;
    broken.push_back(keys[0]);
    broken.back().public_key[0] ^= 1;
    BOOST_CHECK(!m_wallet.ImportMnemonicKeys(broken, existing, error));
    BOOST_CHECK(existing.empty());
    BOOST_CHECK(!m_wallet.HaveKey(keys[0].legacy_key.GetPubKey().GetID()));
    BOOST_CHECK(m_wallet.mapAddressBook.count(keys[0].Destination()) == 0);
    BOOST_REQUIRE(m_wallet.ImportMnemonicKeys(keys, existing, error));
    BOOST_CHECK(m_wallet.HaveKey(keys[0].legacy_key.GetPubKey().GetID()));
    BOOST_CHECK(!m_wallet.HasPQKeys());
}

BOOST_AUTO_TEST_CASE(encrypted_import_reload_and_signing)
{
    if (!pos::experimental::MLDSA44Available()) return;
    wallet_mnemonic::ImportOptions options;
    options.first = 19;
    options.last = 19;
    std::vector<wallet_mnemonic::DerivedKey> keys;
    std::vector<bool> existing;
    std::string error;
    BOOST_REQUIRE(wallet_mnemonic::DeriveKeys(PublicMnemonic(), Params(), options, keys, error));
    const fs::path path = GetDataDir() / "mnemonic-encrypted";
    CKey original;
    original.MakeNewKey(true);
    {
        CWallet wallet("mnemonic-encrypted", WalletDatabase::Create(path));
        bool first_run = false;
        BOOST_REQUIRE(wallet.LoadWallet(first_run) == DBErrors::LOAD_OK);
        { LOCK(wallet.cs_wallet); BOOST_REQUIRE(wallet.AddKeyPubKey(original, original.GetPubKey())); }
        BOOST_REQUIRE(wallet.EncryptWallet(SecureString("wallet-password")));
        BOOST_CHECK(!wallet.ImportMnemonicKeys(keys, existing, error));
        BOOST_REQUIRE(wallet.Unlock(SecureString("wallet-password")));
        BOOST_REQUIRE(wallet.ImportMnemonicKeys(keys, existing, error));
        BOOST_REQUIRE(wallet.Lock());
        {
            BerkeleyBatch batch(wallet.GetDBHandle());
            for (const auto& key : keys) {
                if (key.IsPQ()) {
                    const uint256 id = pos::experimental::GetMLDSA44KeyId(key.public_key);
                    BOOST_CHECK(!batch.Exists(std::make_pair(std::string("pqkey"), id)));
                    BOOST_CHECK(batch.Exists(std::make_pair(std::string("cpqkey"), id)));
                    pos::experimental::MLDSA44Key secret;
                    BOOST_CHECK(!wallet.GetPQKey(id, secret));
                } else {
                    const CPubKey pubkey = key.legacy_key.GetPubKey();
                    BOOST_CHECK(!batch.Exists(std::make_pair(std::string("key"), pubkey)));
                    BOOST_CHECK(batch.Exists(std::make_pair(std::string("ckey"), pubkey)));
                }
            }
        }
        wallet.GetDBHandle().Flush(false);
    }
    {
        CWallet wallet("mnemonic-encrypted", WalletDatabase::Create(path));
        bool first_run = false;
        BOOST_REQUIRE(wallet.LoadWallet(first_run) == DBErrors::LOAD_OK);
        BOOST_CHECK(wallet.IsLocked());
        BOOST_REQUIRE(wallet.Unlock(SecureString("wallet-password")));
        BOOST_CHECK(wallet.HaveKey(original.GetPubKey().GetID()));
        for (const auto& key : keys) {
            BOOST_CHECK(IsMine(wallet, key.Destination()) == ISMINE_SPENDABLE);
            if (key.IsPQ()) {
                pos::experimental::MLDSA44Key secret;
                BOOST_REQUIRE(wallet.GetPQKey(pos::experimental::GetMLDSA44KeyId(key.public_key), secret));
                CKeyingMaterial seed;
                BOOST_REQUIRE(secret.GetSeed(seed));
                BOOST_CHECK(seed == key.pq_seed);
                std::vector<unsigned char> signature;
                BOOST_REQUIRE(secret.Sign({1, 2, 3}, {}, signature));
                BOOST_CHECK(pos::experimental::VerifyMLDSA44(key.public_key, {1, 2, 3}, {}, signature));
            } else {
                CKey secret;
                BOOST_REQUIRE(wallet.GetKey(key.legacy_key.GetPubKey().GetID(), secret));
                BOOST_CHECK(secret == key.legacy_key);
                const uint256 hash = uint256S("01");
                std::vector<unsigned char> signature;
                BOOST_REQUIRE(secret.Sign(hash, signature));
                BOOST_CHECK(secret.GetPubKey().Verify(hash, signature));
            }
        }
        BOOST_REQUIRE(wallet.ImportMnemonicKeys(keys, existing, error));
        for (bool already : existing) BOOST_CHECK(already);
        wallet.GetDBHandle().Flush(true);
    }
    ReleaseDirectoryLocks();
}

BOOST_AUTO_TEST_SUITE_END()
