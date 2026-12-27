// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2017 The Bitcoin Core developers
// Copyright (c) 2018-2025 The Verge Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <wallet/db.h>

#include <addrman.h>
#include <hash.h>
#include <protocol.h>
#include <random.h>
#include <util/strencodings.h>
#include <wallet/walletutil.h>

#include <cstdlib>
#include <stdint.h>

#ifndef WIN32
#include <sys/stat.h>
#endif

#include <boost/thread.hpp>

namespace {
//! Make sure database has a unique fileid within the environment. If it
//! doesn't, throw an error. BDB caches do not work properly when more than one
//! open database has the same fileid (values written to one database may show
//! up in reads to other databases).
//!
//! BerkeleyDB generates unique fileids by default
//! (https://docs.oracle.com/cd/E17275_01/html/programmer_reference/program_copy.html),
//! so Verge should never create different databases with the same fileid, but
//! this error can be triggered if users manually copy database files.
void CheckUniqueFileid(const BerkeleyEnvironment& env, const std::string& filename, Db& db)
{
    if (env.IsMock()) return;

    u_int8_t fileid[DB_FILE_ID_LEN];
    int ret = db.get_mpf()->get_fileid(fileid);
    if (ret != 0) {
        throw std::runtime_error(strprintf("BerkeleyBatch: Can't open database %s (get_fileid failed with %d)", filename, ret));
    }

    for (const auto& item : env.mapDb) {
        u_int8_t item_fileid[DB_FILE_ID_LEN];
        if (item.second && item.second->get_mpf()->get_fileid(item_fileid) == 0 &&
            memcmp(fileid, item_fileid, sizeof(fileid)) == 0) {
            const char* item_filename = nullptr;
            item.second->get_dbname(&item_filename, nullptr);
            throw std::runtime_error(strprintf("BerkeleyBatch: Can't open database %s (duplicates fileid %s from %s)", filename,
                HexStr(std::begin(item_fileid), std::end(item_fileid)),
                item_filename ? item_filename : "(unknown database)"));
        }
    }
}

CCriticalSection cs_db;
std::map<std::string, BerkeleyEnvironment> g_dbenvs GUARDED_BY(cs_db); //!< Map from directory name to open db environment.
} // namespace

BerkeleyEnvironment* GetWalletEnv(const fs::path& wallet_path, std::string& database_filename)
{
    fs::path env_directory;
    if (fs::is_regular_file(wallet_path)) {
        // Special case for backwards compatibility: if wallet path points to an
        // existing file, treat it as the path to a BDB data file in a parent
        // directory that also contains BDB log files.
        env_directory = wallet_path.parent_path();
        database_filename = wallet_path.filename().string();
    } else {
        // Normal case: Interpret wallet path as a directory path containing
        // data and log files.
        env_directory = wallet_path;
        database_filename = "wallet.dat";
    }
    LOCK(cs_db);
    // Note: An unused temporary BerkeleyEnvironment object may be created inside the
    // emplace function if the key already exists. This is a little inefficient,
    // but not a big concern since the map will be changed in the future to hold
    // pointers instead of objects, anyway.
    return &g_dbenvs.emplace(std::piecewise_construct, std::forward_as_tuple(env_directory.string()), std::forward_as_tuple(env_directory)).first->second;
}

//
// BerkeleyBatch
//

bool BerkeleyEnvironment::Close()
{
    if (!fDbEnvInit)
        return true;

    fDbEnvInit = false;

    bool success = true;
    for (auto& db : mapDb) {
        auto count = mapFileUseCount.find(db.first);
        assert(count == mapFileUseCount.end() || count->second == 0);
        if (db.second) {
            if (db.second->close(0) != 0) success = false;
            delete db.second;
            db.second = nullptr;
        }
    }

    int ret = dbenv->close(0);
    if (ret != 0)
        LogPrintf("BerkeleyEnvironment::Close: Error %d closing database environment: %s\n", ret, DbEnv::strerror(ret));
    m_error_file.reset();
    if (!fMockDb)
        DbEnv((u_int32_t)0).remove(strPath.c_str(), 0);
    return success && ret == 0;
}

void BerkeleyEnvironment::Reset()
{
    // A private Berkeley DB cache gets pages from its heap allocator. A new
    // cache must not pick up bytes that were freed with the previous cache.
    static const bool initialized =
        db_env_set_func_malloc([](size_t size) { return std::calloc(1, size); }) == 0 &&
        db_env_set_func_realloc(std::realloc) == 0 &&
        db_env_set_func_free(std::free) == 0;
    if (!initialized) throw std::runtime_error("Unable to configure Berkeley DB allocation");
    dbenv.reset(new DbEnv(DB_CXX_NO_EXCEPTIONS));
    m_error_file.reset();
    fDbEnvInit = false;
    fMockDb = false;
}

BerkeleyEnvironment::BerkeleyEnvironment(const fs::path& dir_path) : strPath(dir_path.string())
{
    Reset();
}

BerkeleyEnvironment::~BerkeleyEnvironment()
{
    Close();
}

bool BerkeleyEnvironment::Open(bool retry)
{
    if (fDbEnvInit)
        return true;

    boost::this_thread::interruption_point();

    fs::path pathIn = strPath;
    TryCreateDirectories(pathIn);
    if (!LockDirectory(pathIn, ".walletlock")) {
        LogPrintf("Cannot obtain a lock on wallet directory %s. Another instance of VERGE may be using it.\n", strPath);
        return false;
    }

    fs::path pathLogDir = pathIn / "database";
    TryCreateDirectories(pathLogDir);
    fs::path pathErrorFile = pathIn / "db.log";
    LogPrintf("BerkeleyEnvironment::Open: LogDir=%s ErrorFile=%s\n", pathLogDir.string(), pathErrorFile.string());

    unsigned int nEnvFlags = 0;
    if (gArgs.GetBoolArg("-privdb", DEFAULT_WALLET_PRIVDB))
        nEnvFlags |= DB_PRIVATE;

    dbenv->set_lg_dir(pathLogDir.string().c_str());
    dbenv->set_cachesize(0, 0x100000, 1); // 1 MiB should be enough for just the wallet
    dbenv->set_lg_bsize(0x10000);
    dbenv->set_lg_max(1048576);
    dbenv->set_lk_max_locks(40000);
    dbenv->set_lk_max_objects(40000);
    m_error_file.reset(fsbridge::fopen(pathErrorFile, "a"));
    dbenv->set_errfile(m_error_file.get());
    dbenv->set_flags(DB_AUTO_COMMIT, 1);
    dbenv->set_flags(DB_TXN_WRITE_NOSYNC, 1);
    dbenv->log_set_config(DB_LOG_AUTO_REMOVE, 1);
    int ret = dbenv->open(strPath.c_str(),
                         DB_CREATE |
                             DB_INIT_LOCK |
                             DB_INIT_LOG |
                             DB_INIT_MPOOL |
                             DB_INIT_TXN |
                             DB_THREAD |
                             DB_RECOVER |
                             nEnvFlags,
                         S_IRUSR | S_IWUSR);
    if (ret != 0) {
        LogPrintf("BerkeleyEnvironment::Open: Error %d opening database environment: %s\n", ret, DbEnv::strerror(ret));
        int ret2 = dbenv->close(0);
        if (ret2 != 0) {
            LogPrintf("BerkeleyEnvironment::Open: Error %d closing failed database environment: %s\n", ret2, DbEnv::strerror(ret2));
        }
        Reset();
        if (retry) {
            // try moving the database env out of the way
            fs::path pathDatabaseBak = pathIn / strprintf("database.%d.bak", GetTime());
            try {
                fs::rename(pathLogDir, pathDatabaseBak);
                LogPrintf("Moved old %s to %s. Retrying.\n", pathLogDir.string(), pathDatabaseBak.string());
            } catch (const fs::filesystem_error&) {
                // failure is ok (well, not really, but it's not worse than what we started with)
            }
            // try opening it again one more time
            if (!Open(false /* retry */)) {
                // if it still fails, it probably means we can't even create the database env
                return false;
            }
        } else {
            return false;
        }
    }

    fDbEnvInit = true;
    fMockDb = false;
    return true;
}

void BerkeleyEnvironment::MakeMock()
{
    if (fDbEnvInit)
        throw std::runtime_error("BerkeleyEnvironment::MakeMock: Already initialized");

    boost::this_thread::interruption_point();

    LogPrint(BCLog::DB, "BerkeleyEnvironment::MakeMock\n");

    dbenv->set_cachesize(1, 0, 1);
    dbenv->set_lg_bsize(10485760 * 4);
    dbenv->set_lg_max(10485760);
    dbenv->set_lk_max_locks(10000);
    dbenv->set_lk_max_objects(10000);
    dbenv->set_flags(DB_AUTO_COMMIT, 1);
    dbenv->log_set_config(DB_LOG_IN_MEMORY, 1);
    int ret = dbenv->open(nullptr,
                         DB_CREATE |
                             DB_INIT_LOCK |
                             DB_INIT_LOG |
                             DB_INIT_MPOOL |
                             DB_INIT_TXN |
                             DB_THREAD |
                             DB_PRIVATE,
                         S_IRUSR | S_IWUSR);
    if (ret > 0)
        throw std::runtime_error(strprintf("BerkeleyEnvironment::MakeMock: Error %d opening database environment.", ret));

    fDbEnvInit = true;
    fMockDb = true;
}

BerkeleyEnvironment::VerifyResult BerkeleyEnvironment::Verify(const std::string& strFile, recoverFunc_type recoverFunc, std::string& out_backup_filename)
{
    LOCK(cs_db);
    assert(mapFileUseCount.count(strFile) == 0);

    Db db(dbenv.get(), 0);
    int result = db.verify(strFile.c_str(), nullptr, nullptr, 0);
    if (result == 0)
        return VerifyResult::VERIFY_OK;
    else if (recoverFunc == nullptr)
        return VerifyResult::RECOVER_FAIL;

    // Try to recover:
    bool fRecovered = (*recoverFunc)(fs::path(strPath) / strFile, out_backup_filename);
    return (fRecovered ? VerifyResult::RECOVER_OK : VerifyResult::RECOVER_FAIL);
}

bool BerkeleyBatch::Recover(const fs::path& file_path, void* callback_data, RecoveryFilter filter, std::string& out_backup_filename)
{
    LOCK(cs_db);
    out_backup_filename.clear();
    std::string filename;
    BerkeleyEnvironment* env = GetWalletEnv(file_path, filename);

    std::vector<BerkeleyEnvironment::KeyValPair> salvaged;
    if (!env->Salvage(filename, true, salvaged) || salvaged.empty()) {
        LogPrintf("Could not salvage a complete set of records from %s\n", filename);
        return false;
    }

    const std::string backup = strprintf("%s.%d.bak", filename, GetTime());
    const std::string staged = backup + ".recovering";
    Db copy(env->dbenv.get(), 0);
    const int open_result = copy.open(nullptr, staged.c_str(), "main", DB_BTREE,
                                      DB_CREATE | DB_EXCL, 0);
    if (open_result != 0) {
        LogPrintf("Cannot create recovery database %s: %d\n", staged, open_result);
        copy.close(0);
        return false;
    }

    const auto abort = [](DbTxn* txn) {
        const int result = txn->abort();
        if (result != 0) LogPrintf("Wallet recovery transaction abort failed: %d\n", result);
    };
    using RecoveryTransaction = std::unique_ptr<DbTxn, decltype(abort)>;

    const auto write_records = [&]() {
        RecoveryTransaction txn(env->TxnBegin(0), abort);
        if (!txn) return false;

        size_t written = 0;
        for (auto& row : salvaged) {
            if (filter) {
                const auto decision = filter(callback_data, CDataStream(row.first, SER_DISK, CLIENT_VERSION),
                                             CDataStream(row.second, SER_DISK, CLIENT_VERSION));
                if (decision == RecoveryRecord::SKIP) continue;
                if (decision == RecoveryRecord::UNREADABLE) return false;
            }
            Dbt key(row.first.data(), row.first.size());
            Dbt value(row.second.data(), row.second.size());
            if (copy.put(txn.get(), &key, &value, DB_NOOVERWRITE) != 0) return false;
            ++written;
        }

        return written > 0 && txn.release()->commit(DB_TXN_SYNC) == 0;
    };

    const bool written = write_records();
    const int close_result = copy.close(0);
    Db verifier(env->dbenv.get(), 0);
    const bool verified = written && close_result == 0 &&
                          verifier.verify(staged.c_str(), nullptr, nullptr, 0) == 0;

    const auto publish = [&]() {
        // Publish both renames together so a failure leaves the original at its existing path.
        RecoveryTransaction txn(env->TxnBegin(0), abort);
        if (!txn) return false;
        if (env->dbenv->dbrename(txn.get(), filename.c_str(), nullptr, backup.c_str(), 0) != 0 ||
            env->dbenv->dbrename(txn.get(), staged.c_str(), nullptr, filename.c_str(), 0) != 0) {
            return false;
        }
        return txn.release()->commit(DB_TXN_SYNC) == 0;
    };

    if (!verified || !publish()) {
        LogPrintf("Could not complete wallet recovery for %s\n", filename);
        const int result = env->dbenv->dbremove(nullptr, staged.c_str(), nullptr, DB_AUTO_COMMIT);
        if (result != 0) LogPrintf("Could not remove recovery database %s: %d\n", staged, result);
        return false;
    }

    out_backup_filename = backup;
    LogPrintf("Recovered %s and backed up the original as %s\n", filename, backup);
    return true;
}

bool BerkeleyBatch::VerifyEnvironment(const fs::path& file_path, std::string& errorStr)
{
    std::string walletFile;
    BerkeleyEnvironment* env = GetWalletEnv(file_path, walletFile);
    fs::path walletDir = env->Directory();

    LogPrintf("Using BerkeleyDB version %s\n", DbEnv::version(0, 0, 0));
    LogPrintf("Using wallet %s\n", walletFile);

    // Wallet file must be a plain filename without a directory
    if (walletFile != fs::path(walletFile).filename().string())
    {
        errorStr = strprintf(_("Wallet %s resides outside wallet directory %s"), walletFile, walletDir.string());
        return false;
    }

    if (!env->Open(true /* retry */)) {
        errorStr = strprintf(_("Error initializing wallet database environment %s!"), walletDir);
        return false;
    }

    return true;
}

bool BerkeleyBatch::VerifyDatabaseFile(const fs::path& file_path, std::string& warningStr, std::string& errorStr, BerkeleyEnvironment::recoverFunc_type recoverFunc)
{
    std::string walletFile;
    BerkeleyEnvironment* env = GetWalletEnv(file_path, walletFile);
    fs::path walletDir = env->Directory();

    if (fs::exists(walletDir / walletFile))
    {
        std::string backup_filename;
        BerkeleyEnvironment::VerifyResult r = env->Verify(walletFile, recoverFunc, backup_filename);
        if (r == BerkeleyEnvironment::VerifyResult::RECOVER_OK)
        {
            warningStr = strprintf(_("Warning: Wallet file corrupt, data salvaged!"
                                     " Original %s saved as %s in %s; if"
                                     " your balance or transactions are incorrect you should"
                                     " restore from a backup."),
                                   walletFile, backup_filename, walletDir);
        }
        if (r == BerkeleyEnvironment::VerifyResult::RECOVER_FAIL)
        {
            errorStr = strprintf(_("%s corrupt, salvage failed"), walletFile);
            return false;
        }
    }
    // also return true if files does not exists
    return true;
}

/* End of headers, beginning of key/value data */
static const char *HEADER_END = "HEADER=END";
/* End of key/value data */
static const char *DATA_END = "DATA=END";

bool BerkeleyEnvironment::Salvage(const std::string& strFile, bool fAggressive, std::vector<BerkeleyEnvironment::KeyValPair>& vResult)
{
    LOCK(cs_db);
    assert(mapFileUseCount.count(strFile) == 0);

    u_int32_t flags = DB_SALVAGE;
    if (fAggressive)
        flags |= DB_AGGRESSIVE;

    std::stringstream strDump;

    Db db(dbenv.get(), 0);
    int result = db.verify(strFile.c_str(), nullptr, &strDump, flags);
    if (result == DB_VERIFY_BAD) {
        LogPrintf("BerkeleyEnvironment::Salvage: Database salvage found errors, all data may not be recoverable.\n");
        if (!fAggressive) {
            LogPrintf("BerkeleyEnvironment::Salvage: Rerun with aggressive mode to ignore errors and continue.\n");
            return false;
        }
    }
    if (result != 0 && result != DB_VERIFY_BAD) {
        LogPrintf("BerkeleyEnvironment::Salvage: Database salvage failed with result %d.\n", result);
        return false;
    }

    // Format of bdb dump is ascii lines:
    // header lines...
    // HEADER=END
    //  hexadecimal key
    //  hexadecimal value
    //  ... repeated
    // DATA=END

    std::string strLine;
    while (!strDump.eof() && strLine != HEADER_END)
        getline(strDump, strLine); // Skip past header

    std::string keyHex, valueHex;
    while (!strDump.eof() && keyHex != DATA_END) {
        getline(strDump, keyHex);
        if (keyHex != DATA_END) {
            if (strDump.eof())
                break;
            getline(strDump, valueHex);
            if (valueHex == DATA_END) {
                LogPrintf("BerkeleyEnvironment::Salvage: WARNING: Number of keys in data does not match number of values.\n");
                break;
            }
            vResult.push_back(make_pair(ParseHex(keyHex), ParseHex(valueHex)));
        }
    }

    if (keyHex != DATA_END) {
        LogPrintf("BerkeleyEnvironment::Salvage: WARNING: Unexpected end of file while reading salvage output.\n");
        return false;
    }

    return (result == 0);
}


bool BerkeleyEnvironment::CheckpointLSN(const std::string& strFile)
{
    return dbenv->txn_checkpoint(0, 0, 0) == 0 &&
           (fMockDb || dbenv->lsn_reset(strFile.c_str(), 0) == 0);
}


BerkeleyBatch::BerkeleyBatch(BerkeleyDatabase& database, const char* pszMode, bool fFlushOnCloseIn) : pdb(nullptr), activeTxn(nullptr)
{
    fReadOnly = (!strchr(pszMode, '+') && !strchr(pszMode, 'w'));
    fFlushOnClose = fFlushOnCloseIn;
    env = database.env;
    if (database.IsDummy()) {
        return;
    }
    const std::string &strFilename = database.strFile;

    bool fCreate = strchr(pszMode, 'c') != nullptr;
    unsigned int nFlags = DB_THREAD;
    if (fCreate)
        nFlags |= DB_CREATE;

    {
        LOCK(cs_db);
        if (!env->Open(false /* retry */))
            throw std::runtime_error("BerkeleyBatch: Failed to open database environment.");

        pdb = env->mapDb[strFilename];
        if (pdb == nullptr) {
            int ret;
            std::unique_ptr<Db> pdb_temp = MakeUnique<Db>(env->dbenv.get(), 0);

            bool fMockDb = env->IsMock();
            if (fMockDb) {
                DbMpoolFile* mpf = pdb_temp->get_mpf();
                ret = mpf->set_flags(DB_MPOOL_NOFILE, 1);
                if (ret != 0) {
                    throw std::runtime_error(strprintf("BerkeleyBatch: Failed to configure for no temp file backing for database %s", strFilename));
                }
            }

            ret = pdb_temp->open(nullptr,                             // Txn pointer
                            fMockDb ? nullptr : strFilename.c_str(),  // Filename
                            fMockDb ? strFilename.c_str() : "main",   // Logical db name
                            DB_BTREE,                                 // Database type
                            nFlags,                                   // Flags
                            0);

            if (ret != 0) {
                throw std::runtime_error(strprintf("BerkeleyBatch: Error %d, can't open database %s", ret, strFilename));
            }

            // Call CheckUniqueFileid on the containing BDB environment to
            // avoid BDB data consistency bugs that happen when different data
            // files in the same environment have the same fileid.
            //
            // Also call CheckUniqueFileid on all the other g_dbenvs to prevent
            // verge from opening the same data file through another
            // environment when the file is referenced through equivalent but
            // not obviously identical symlinked or hard linked or bind mounted
            // paths. In the future a more relaxed check for equal inode and
            // device ids could be done instead, which would allow opening
            // different backup copies of a wallet at the same time. Maybe even
            // more ideally, an exclusive lock for accessing the database could
            // be implemented, so no equality checks are needed at all. (Newer
            // versions of BDB have an set_lk_exclusive method for this
            // purpose, but the older version we use does not.)
            // In-memory test databases have no fileid to compare with disk
            // environments. Real wallets always retain the cross-env check.
            if (!fMockDb) {
                for (auto& other : g_dbenvs) {
                    CheckUniqueFileid(other.second, strFilename, *pdb_temp);
                }
            }

            pdb = pdb_temp.release();
            env->mapDb[strFilename] = pdb;

            if (fCreate && !Exists(std::string("version"))) {
                bool fTmp = fReadOnly;
                fReadOnly = false;
                WriteVersion(CLIENT_VERSION);
                fReadOnly = fTmp;
            }
        }
        ++env->mapFileUseCount[strFilename];
        strFile = strFilename;
    }
}

void BerkeleyBatch::Flush()
{
    if (activeTxn)
        return;

    // Flush database activity from memory pool to disk log
    unsigned int nMinutes = 0;
    if (fReadOnly)
        nMinutes = 1;

    env->dbenv->txn_checkpoint(nMinutes ? gArgs.GetArg("-dblogsize", DEFAULT_WALLET_DBLOGSIZE) * 1024 : 0, nMinutes, 0);
}

void BerkeleyDatabase::IncrementUpdateCounter()
{
    ++nUpdateCounter;
}

void BerkeleyBatch::Close()
{
    if (!pdb)
        return;
    if (activeTxn)
        activeTxn->abort();
    activeTxn = nullptr;
    pdb = nullptr;

    if (fFlushOnClose)
        Flush();

    {
        LOCK(cs_db);
        --env->mapFileUseCount[strFile];
    }
}

bool BerkeleyEnvironment::CloseDb(const std::string& strFile)
{
    LOCK(cs_db);
    Db*& handle = mapDb[strFile];
    if (!handle) return true;
    const int result = handle->close(0);
    delete handle;
    handle = nullptr;
    return result == 0;
}

bool BerkeleyEnvironment::ResetAfterRewrite()
{
    AssertLockHeld(cs_db);
    for (const auto& file : mapFileUseCount) {
        if (file.second != 0) return false;
    }
    for (const auto& file : mapFileUseCount) {
        if (!CloseDb(file.first) || !CheckpointLSN(file.first)) return false;
    }
    mapFileUseCount.clear();
    const bool closed = Close();
    Reset();
    if (!closed) return false;
    boost::system::error_code ec;
    fs::remove_all(Directory() / "database", ec);
    return !ec;
}

static bool CopyWalletRecords(BerkeleyBatch& source, Db& dest, const char* skip, bool update_version)
{
    const auto close_cursor = [](Dbc* cursor) { cursor->close(); };
    std::unique_ptr<Dbc, decltype(close_cursor)> cursor(source.GetCursor(), close_cursor);
    if (!cursor) return false;
    const size_t skip_size = skip ? strlen(skip) : 0;
    const char version_key[] = "\x07version";
    while (true) {
        CDataStream key(SER_DISK, CLIENT_VERSION);
        CDataStream value(SER_DISK, CLIENT_VERSION);
        const int result = source.ReadAtCursor(cursor.get(), key, value);
        if (result == DB_NOTFOUND) return cursor.release()->close() == 0;
        if (result != 0) return false;
        if (skip_size && key.size() >= skip_size && memcmp(key.data(), skip, skip_size) == 0) continue;
        if (update_version && key.size() == sizeof(version_key) - 1 && memcmp(key.data(), version_key, key.size()) == 0) {
            value.clear();
            value << CLIENT_VERSION;
        }
        Dbt db_key(key.data(), key.size());
        Dbt db_value(value.data(), value.size());
        if (dest.put(nullptr, &db_key, &db_value, DB_NOOVERWRITE) != 0) return false;
    }
}

// Stage the output alongside its destination to keep the replacement on one
// filesystem. Never copy unused pages or use the source wallet's cache.
static bool WriteCleanWallet(BerkeleyDatabase& database, const fs::path& destination,
                             const char* skip, BerkeleyEnvironment* reset_environment)
{
    const fs::path staging = destination.parent_path() / (".wallet-rewrite-" + GetRandHash().ToString().substr(0, 16));
    boost::system::error_code ec;
    if (!fs::create_directory(staging, ec)) return false;

    const char* const filename = "wallet.dat";
    bool copied = false;
    try {
        // A fresh file-backed pool starts with zeroed pages. The destination
        // cache only handles the logical records written by the copy.
        DbEnv clean_env(DB_CXX_NO_EXCEPTIONS);
        if (clean_env.open(staging.string().c_str(), DB_CREATE | DB_INIT_MPOOL, 0600) == 0) {
            {
                Db dest(&clean_env, DB_CXX_NO_EXCEPTIONS);
                if (dest.open(nullptr, filename, "main", DB_BTREE, DB_CREATE | DB_EXCL, 0600) == 0) {
                    BerkeleyBatch source(database, "r", /*fFlushOnCloseIn=*/false);
                    copied = CopyWalletRecords(source, dest, skip, reset_environment != nullptr) && dest.sync(0) == 0;
                }
                copied = dest.close(0) == 0 && copied;
            }
            copied = clean_env.close(0) == 0 && copied;
        }
        if (copied && reset_environment) {
            // Drop the source cache and its old transaction logs before the
            // replacement is opened for writes in the regular environment.
            copied = reset_environment->ResetAfterRewrite();
        }
    } catch (const std::exception& e) {
        copied = false;
        LogPrintf("Could not copy wallet records: %s\n", e.what());
    }
    const bool replaced = copied && RenameOver(staging / filename, destination);
    fs::remove_all(staging, ec);
    if (ec) LogPrintf("Could not remove wallet copy staging directory: %s\n", ec.message());
    return replaced;
}

bool BerkeleyBatch::Rewrite(BerkeleyDatabase& database, const char* pszSkip)
{
    if (database.IsDummy()) return true;
    BerkeleyEnvironment *env = database.env;
    if (env->IsMock()) return pszSkip == nullptr;
    const std::string& strFile = database.strFile;
    while (true) {
        {
            LOCK(cs_db);
            if (!env->mapFileUseCount.count(strFile) || env->mapFileUseCount[strFile] == 0) {
                if (!env->CloseDb(strFile) || !env->CheckpointLSN(strFile)) {
                    LogPrintf("BerkeleyBatch::Rewrite: Could not checkpoint database %s\n", strFile);
                    return false;
                }
                env->mapFileUseCount.erase(strFile);

                const bool replaced = WriteCleanWallet(database, env->Directory() / strFile, pszSkip, env);
                if (!replaced) LogPrintf("BerkeleyBatch::Rewrite: Failed to rewrite database file %s\n", strFile);
                return replaced;
            }
        }
        UninterruptibleSleep(std::chrono::milliseconds{100});
    }
}


void BerkeleyEnvironment::Flush(bool fShutdown)
{
    int64_t nStart = GetTimeMillis();
    // Flush log data to the actual data file on all files that are not in use
    LogPrint(BCLog::DB, "BerkeleyEnvironment::Flush: Flush(%s)%s\n", fShutdown ? "true" : "false", fDbEnvInit ? "" : " database not started");
    if (!fDbEnvInit)
        return;
    {
        LOCK(cs_db);
        std::map<std::string, int>::iterator mi = mapFileUseCount.begin();
        while (mi != mapFileUseCount.end()) {
            std::string strFile = (*mi).first;
            int nRefCount = (*mi).second;
            LogPrint(BCLog::DB, "BerkeleyEnvironment::Flush: Flushing %s (refcount = %d)...\n", strFile, nRefCount);
            if (nRefCount == 0) {
                // Move log data to the dat file
                CloseDb(strFile);
                LogPrint(BCLog::DB, "BerkeleyEnvironment::Flush: %s checkpoint\n", strFile);
                dbenv->txn_checkpoint(0, 0, 0);
                LogPrint(BCLog::DB, "BerkeleyEnvironment::Flush: %s detach\n", strFile);
                if (!fMockDb)
                    dbenv->lsn_reset(strFile.c_str(), 0);
                LogPrint(BCLog::DB, "BerkeleyEnvironment::Flush: %s closed\n", strFile);
                mapFileUseCount.erase(mi++);
            } else
                mi++;
        }
        LogPrint(BCLog::DB, "BerkeleyEnvironment::Flush: Flush(%s)%s took %15dms\n", fShutdown ? "true" : "false", fDbEnvInit ? "" : " database not started", GetTimeMillis() - nStart);
        if (fShutdown) {
            char** listp;
            if (mapFileUseCount.empty()) {
                dbenv->log_archive(&listp, DB_ARCH_REMOVE);
                Close();
                if (!fMockDb)
                    fs::remove_all(fs::path(strPath) / "database");
            }
        }
    }
}

bool BerkeleyBatch::PeriodicFlush(BerkeleyDatabase& database)
{
    if (database.IsDummy()) {
        return true;
    }
    bool ret = false;
    BerkeleyEnvironment *env = database.env;
    const std::string& strFile = database.strFile;
    TRY_LOCK(cs_db, lockDb);
    if (lockDb)
    {
        // Don't do this if any databases are in use
        int nRefCount = 0;
        std::map<std::string, int>::iterator mit = env->mapFileUseCount.begin();
        while (mit != env->mapFileUseCount.end())
        {
            nRefCount += (*mit).second;
            mit++;
        }

        if (nRefCount == 0)
        {
            boost::this_thread::interruption_point();
            std::map<std::string, int>::iterator mi = env->mapFileUseCount.find(strFile);
            if (mi != env->mapFileUseCount.end())
            {
                LogPrint(BCLog::DB, "Flushing %s\n", strFile);
                int64_t nStart = GetTimeMillis();

                // Flush wallet file so it's self contained
                env->CloseDb(strFile);
                env->CheckpointLSN(strFile);

                env->mapFileUseCount.erase(mi++);
                LogPrint(BCLog::DB, "Flushed %s %dms\n", strFile, GetTimeMillis() - nStart);
                ret = true;
            }
        }
    }

    return ret;
}

bool BerkeleyDatabase::Rewrite(const char* pszSkip)
{
    return BerkeleyBatch::Rewrite(*this, pszSkip);
}

bool BerkeleyDatabase::Backup(const std::string& strDest, bool clean_copy)
{
    if (IsDummy()) {
        return false;
    }
    while (true)
    {
        {
            LOCK(cs_db);
            if (!env->mapFileUseCount.count(strFile) || env->mapFileUseCount[strFile] == 0)
            {
                // Flush log data to the dat file
                if (!env->CloseDb(strFile) || !env->CheckpointLSN(strFile)) return false;
                env->mapFileUseCount.erase(strFile);

                // Copy wallet file
                fs::path pathSrc = env->Directory() / strFile;
                fs::path pathDest(strDest);
                if (fs::is_directory(pathDest))
                    pathDest /= strFile;

                try {
                    if (fs::exists(pathDest) && fs::equivalent(pathSrc, pathDest)) {
                        LogPrintf("cannot backup to wallet source file %s\n", pathDest.string());
                        return false;
                    }

                    if (clean_copy) {
                        if (!WriteCleanWallet(*this, pathDest, nullptr, /*reset_environment=*/nullptr)) {
                            LogPrintf("could not create encrypted wallet backup %s\n", pathDest.string());
                            return false;
                        }
                        return true;
                    }

                    if (fs::exists(pathDest)) fs::remove(pathDest);
                    fs::copy_file(pathSrc, pathDest);
                    LogPrintf("copied %s to %s\n", strFile, pathDest.string());
                    return true;
                } catch (const fs::filesystem_error& e) {
                    LogPrintf("error copying %s to %s - %s\n", strFile, pathDest.string(), e.what());
                    return false;
                }
            }
        }
        UninterruptibleSleep(std::chrono::milliseconds{100});
    }
}

void BerkeleyDatabase::Flush(bool shutdown)
{
    if (!IsDummy()) {
        env->Flush(shutdown);
    }
}
