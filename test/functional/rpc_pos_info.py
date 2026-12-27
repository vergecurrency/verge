#!/usr/bin/env python3
# Copyright (c) 2026 The Verge Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.

"""Check wallet-independent PoS statistics, block metadata and PQ bond decoding."""

from decimal import Decimal
from pathlib import Path

from test_framework.test_framework import VergeTestFramework
from test_framework.util import assert_equal, assert_raises_rpc_error


class PoSInfoTest(VergeTestFramework):
    def set_test_params(self):
        self.num_nodes = 3
        self.setup_clean_chain = True
        self.extra_args = [["-without-tor", "-posactivationheight=1500"],
                           ["-without-tor", "-posactivationheight=721"],
                           ["-without-tor"]]

    def setup_network(self):
        # Keep the empty-stake chain separate from the normal activation test.
        self.setup_nodes()

    def check_late_unbond(self):
        self.restart_node(2, ["-without-tor", "-posactivationheight=1500"])
        node = self.nodes[2]
        node.setstaking(False)
        node.backupwallet(str(Path(node.datadir) / "pq-internal-backup.dat"))
        mining = node.getnewaddress("mining", "legacy")

        def mine_to(height):
            while node.getblockcount() < height:
                node.generatetoaddress(min(100, height - node.getblockcount()), mining)

        mine_to(779)
        bond = node.createbond(1000)
        mine_to(780)  # The last useful height.
        late = node.createbond(1000)
        mine_to(1260)
        stats = node.getposnetworkstats()
        # The forecast matches the snapshot consensus recorded at this height.
        assert_equal(stats["eligible_snapshot"]["bonds"], 1)
        assert_equal(stats["activation_readiness"]["projected_stake"], {"count": 1, "amount": 1000})
        assert_equal(stats["health"]["flags"], [])
        node.unbond(bond["txid"], bond["vout"])
        mine_to(1261)
        stats = node.getposnetworkstats()
        assert_equal(stats["eligible_snapshot"]["bonds"], 1)
        assert_equal(stats["bonds"]["total"]["count"], 1)
        assert_equal(node.getbondinfo(late["txid"], late["vout"])["creation_height"], 781)
        assert_equal(stats["activation_readiness"]["projected_stake"], {"count": 0, "amount": 0})
        assert_equal(stats["health"]["flags"], ["no_projected_stake"])

    def check_empty_snapshot(self):
        node = self.nodes[1]
        node.setstaking(False)
        mining = node.getnewaddress("mining", "legacy")
        # The initial snapshot is taken two 120-slot epochs before height 721.
        for count in [100] * 4 + [80]:
            node.generatetoaddress(count, mining)
        stats = node.getposnetworkstats()
        assert_equal(stats["eligible_snapshot"]["available"], False)
        # Activation at 721 leaves height 1 as the last useful bonding height.
        assert_equal(stats["activation_readiness"]["last_bond_height"], 1)
        assert_equal(stats["activation_readiness"]["blocks_remaining"], 0)
        assert_equal(stats["activation_readiness"]["projected_stake"], {"count": 0, "amount": 0})
        assert_equal(stats["health"]["flags"], ["no_projected_stake"])
        assert_equal(stats["health"]["status"], "warning")
        snapshot_block = node.generatetoaddress(1, mining)[0]
        stats = node.getposnetworkstats()
        assert_equal(stats["eligible_snapshot"]["available"], True)
        assert_equal(stats["eligible_snapshot"]["bonds"], 0)
        assert_equal(stats["health"]["flags"], ["empty_snapshot"])
        assert_equal(stats["health"]["status"], "warning")
        node.invalidateblock(snapshot_block)
        assert_equal(node.getposnetworkstats()["health"]["flags"], ["no_projected_stake"])
        node.reconsiderblock(snapshot_block)
        for count in [100, 100, 39]:
            node.generatetoaddress(count, mining)
        assert_equal(node.getblockcount(), 720)
        tip_time = node.getblockheader(node.getbestblockhash())["time"]
        node.setmocktime(tip_time + 600)
        stats = node.getposnetworkstats()
        assert_equal(stats["next_block_proof"], "pos")
        assert_equal(stats["health"]["status"], "warning")
        assert_equal(set(stats["health"]["flags"]), {"empty_snapshot", "stale_tip"})

        self.log.info("No block of either proof type can extend a chain with an empty initial snapshot")
        best = node.getbestblockhash()
        first_slot = (tip_time // 30 + 1) * 30
        # Cover the first slot, later epochs and a 60-day gap. Waiting does not mature a bond.
        for slot in [0, 1, 119, 120, 240, 360, 2880, 172800]:
            node.setmocktime(first_slot + slot * 30)
            assert_raises_rpc_error(-1, "required stake snapshot is empty", node.generatestake)
            assert_equal(node.getblockcount(), 720)
        assert_raises_rpc_error(-1, "bad-pow-after-pos", node.generatetoaddress, 1, mining)
        assert_equal(node.getblockcount(), 720)
        assert_equal(node.getbestblockhash(), best)

    def check_readiness(self, bonds, remaining, flags, low_stake=False):
        stats = self.nodes[0].getposnetworkstats()
        assert_equal(stats["activation_readiness"], {
            "last_bond_height": 780, "blocks_remaining": remaining,
            "projected_stake": {"count": bonds, "amount": bonds * 2000}, "low_stake": low_stake})
        assert_equal(stats["health"]["flags"], flags)

    def check_counts(self, bonds, rewards, withdrawals):
        self.check_pq_contract()
        info = self.nodes[0].getposinfo()
        assert_equal(info["tracked_bonds"], bonds)
        assert_equal(info["unique_reward_keys"], rewards)
        assert_equal(info["unique_withdrawal_keys"], withdrawals)
        stats = self.nodes[0].getposnetworkstats()
        assert_equal(stats["schema_version"], 1)
        assert_equal(stats["network"], "regtest")
        assert_equal(stats["bestblockhash"], info["best_block_hash"])
        assert_equal(stats["state_block_hash"], info["state_block_hash"])
        assert_equal(stats["height"], info["current_height"])
        assert_equal(stats["bonds"]["total"], {"count": bonds, "amount": Decimal(bonds * 2000)})
        categories = ["immature", "awaiting_activation", "awaiting_snapshot", "eligible", "eligibility_locked"]
        assert_equal(sum(stats["bonds"][key]["count"] for key in categories), bonds)
        assert_equal(sum(stats["bonds"][key]["amount"] for key in categories), bonds * 2000)
        assert_equal(stats["bonds"]["mempool_included"], False)
        assert_equal(stats["bonds"]["unbonding_totals_available"], False)
        assert "peers" not in stats
        return stats

    def check_pq_contract(self):
        node = self.nodes[0]
        info = node.getpqinfo()
        height = node.getblockcount()
        assert_equal(info["schema_version"], 1)
        assert_equal(info["network"], "regtest")
        assert_equal(info["network_id"], 3)
        assert_equal(info["genesis_hash"], node.getblockhash(0))
        assert_equal(info["atomic_units_per_coin"], 1000000)
        assert_equal(info["activation"], {"bond_rules_height": 1, "pq_spending_height": 1, "pos_height": 1500})
        chain = info["chain"]
        assert_equal(chain["height"], height)
        assert_equal(chain["best_block_hash"], node.getbestblockhash())
        assert_equal(chain["pos_active"], height >= 1500)
        assert_equal(chain["next_block_height"], height + 1)
        assert_equal(chain["next_block_proof"], "pos" if height + 1 >= 1500 else "pow")
        assert_equal(chain["pq_spending_active"], True)
        assert isinstance(chain["initial_block_download"], bool)
        assert isinstance(chain["current_for_services"], bool)
        addresses = info["addresses"]
        assert_equal(addresses["hrp"], "vergeqxreg")
        assert_equal(addresses["accepted_hrps"], ["vergeqxreg", "xvgrpq"])
        assert_equal(addresses["encoding"], "bech32m")
        assert_equal(addresses["has_witness_version"], False)
        assert_equal(addresses["single_key_payload_bytes"], 32)
        assert_equal(addresses["multisig_payload_bytes"], 33)
        assert_equal(addresses["multisig_payload_version"], 1)
        assert_equal(info["headers"], {
            "pow_bytes": 80, "pos_bytes": 112, "pos_version_bit": 1 << 15,
            "pos_discriminator_nbits": 0, "pos_required_nonce": 0,
            "pow_block_id_hash": "scrypt-1024-1-1-256", "pos_block_id_hash": "sha256d"})
        assert_equal(info["transactions"], {
            "timestamp": True, "segwit": False, "pos_version": 0x05475658,
            "pos_replay_marker": 0x47565800, "pos_sighash_flag": 0x40})
        signing = info["signing"]
        assert_equal(signing["algorithm"], "ML-DSA-44")
        assert_equal(signing["backend_available"], True)
        assert_equal(signing["key_seed_bytes"], 32)
        assert_equal(signing["public_key_bytes"], 1312)
        assert_equal(signing["signature_bytes"], 2420)
        assert_equal(signing["key_id_domain"], "Verge/PQKey/MLDSA44/v1")
        assert_equal(signing["transaction_context"], "Verge/Transaction/MLDSA44/v1")
        assert_equal(signing["pos_replay_domain"], "VergePoS/TxSignature/v1")
        limits = info["limits"]
        assert_equal(limits["next_block_max_bytes"], 8000000 if height + 1 >= 1500 else 1000000)
        assert_equal(limits["next_block_max_weight"], limits["next_block_max_bytes"] * 4)
        assert_equal(limits["pre_pos_script_sig_max_bytes"], 10000)
        assert_equal(limits["pq_multisig_script_sig_max_bytes"], 20000)
        assert_equal(limits["pq_signature_sigop_cost"], 200)
        # No wallet-specific state or private material is part of this contract.
        assert_equal(set(info), {"schema_version", "network", "network_id", "genesis_hash",
                               "atomic_units_per_coin", "chain", "activation", "addresses",
                               "headers", "transactions", "signing", "limits"})
        return info

    def check_block(self, block_hash):
        node = self.nodes[0]
        block = node.getblock(block_hash)
        detailed = node.getblock(block_hash, 2)
        raw_size = len(bytes.fromhex(node.getblock(block_hash, 0)))
        assert_equal(block["size"], raw_size)
        assert_equal(sum(block["size_breakdown"].values()), raw_size)
        assert_equal(block["size_breakdown"]["transaction_bytes"],
                     sum(tx["size"] for tx in detailed["tx"]))
        assert_equal(block["size_breakdown"], detailed["size_breakdown"])
        assert_equal(block["output_stats"], detailed["output_stats"])
        expected_limit = 8000000 if block["proof"] == "pos" else 1000000
        assert_equal(block["capacity"]["max_block_bytes"], expected_limit)
        assert_equal(block["capacity"]["max_block_weight"], expected_limit * 4)
        assert abs(block["capacity"]["used_percent"] -
                   Decimal(100) * block["weight"] / (expected_limit * 4)) < Decimal("0.000001")
        if block["proof"] == "pos":
            pos = block["pos"]
            assert_equal(pos, detailed["pos"])
            assert_equal(pos["version"], 2)
            assert_equal(pos["authentication_scheme"], "schnorr-mldsa44-v2")
            assert_equal(pos["eligibility_scheme"], "public-stake-weighted-v1")
            assert_equal(pos["extension_bytes"], block["size_breakdown"]["pos_extension_bytes"])
            assert_equal(1 + sum(pos[key] for key in ["stake_proof_bytes", "authorization_bytes", "votes_bytes",
                                                     "block_evidence_bytes", "vote_evidence_bytes"]),
                         pos["extension_bytes"])
            assert_equal(pos["global_slot"], block["time"] // 30)
        else:
            assert "pos" not in block
            assert_equal(block["size_breakdown"]["pos_extension_bytes"], 0)
        return detailed

    def stake(self, slots=1):
        self.timestamp += slots * 30
        self.nodes[0].setmocktime(self.timestamp)
        return self.nodes[0].generatestake()

    def check_finality_protection(self):
        node = self.nodes[0]
        info = node.getblockchaininfo()
        assert_equal(info["reorgprotectionmode"], "pos-finality")
        assert_equal(info["maxreorgdepth"], None)
        finalized = node.getposinfo()["finalized"]
        if finalized:
            assert_equal(info["reorgprotectedheight"], finalized["height"])
            assert_equal(info["reorgprotectedhash"], finalized["hash"])
        else:
            assert_equal(info["reorgprotectedheight"], None)
            assert_equal(info["reorgprotectedhash"], None)
        return finalized

    def run_test(self):
        self.log.info("No stake warning is given when activation is not scheduled")
        unscheduled = self.nodes[2]
        unscheduled.generatetoaddress(1, unscheduled.getnewaddress("mining", "legacy"))
        stats = unscheduled.getposnetworkstats()
        assert "activation_readiness" not in stats
        assert_equal(stats["health"]["flags"], [])

        self.log.info("Withdrawing all stake after the snapshot is reported before activation")
        self.check_late_unbond()

        self.log.info("An empty initial snapshot warns before activation and while waiting for PoS")
        self.check_empty_snapshot()
        node = self.nodes[0]
        node.setstaking(False)
        pow_info = node.getblockchaininfo()
        assert_equal(pow_info["reorgprotectionmode"], "pow-depth")
        assert_equal(pow_info["maxreorgdepth"], 6)
        assert "size_breakdown" in node.help("getblock")
        assert "size_breakdown" not in node.help("getblockheader")
        self.check_counts(0, 0, 0)
        trusted = node.getposinfo()["trusted_checkpoint"]
        assert_equal(trusted["configured"], False)
        assert_equal(trusted["refresh_recommended"], False)
        assert_equal(trusted["maximum_age_blocks"], 20160)
        mining = node.getnewaddress("mining", "legacy")
        for count in [100] * 7 + [31]:
            node.generatetoaddress(count, mining)

        self.log.info("Missing stake is reported while there is still time to bond")
        self.check_readiness(0, 49, ["no_projected_stake"])

        self.log.info("Count full PQ IDs and deduplicate each owner credential separately")
        node.backupwallet(str(Path(node.datadir) / "pq-internal-backup.dat"))
        bonds = [node.createbond(2000) for _ in range(2)]
        self.check_counts(0, 0, 0)  # Mempool bonds are not confirmed stake.
        block = self.check_block(node.generatetoaddress(1, mining)[0])
        assert_equal(block["output_stats"]["bonds_created"], {"count": 2, "amount": 4000})
        stats = self.check_counts(2, 2, 2)
        assert_equal(stats["bonds"]["immature"]["count"], 2)
        self.check_readiness(2, 48, [])
        node.generatetoaddress(48, mining)
        self.check_readiness(2, 0, [])
        bonds.append(node.createbond(2000, bonds[1]["reward_address"], bonds[0]["withdrawal_address"]))
        node.generatetoaddress(1, mining)
        self.check_counts(3, 2, 2)
        self.check_readiness(2, 0, [])  # Height 781 is one block too late.
        for bond in bonds:
            info = node.getbondinfo(bond["txid"], bond["vout"])
            assert_equal(info["credential_version"], 2)
            assert_equal(info["reward_address"], bond["reward_address"])
            assert_equal(info["withdrawal_address"], bond["withdrawal_address"])
            tx = node.getrawtransaction(bond["txid"], True, node.getblockhash(info["creation_height"]))
            decoded = tx["vout"][bond["vout"]]["scriptPubKey"]["pos"]
            assert_equal(decoded["type"], "bond")
            assert_equal(decoded["version"], 2)
            assert_equal(decoded["reward_address"], bond["reward_address"])
            assert_equal(decoded["withdrawal_address"], bond["withdrawal_address"])
            assert_equal(node.decoderawtransaction(tx["hex"])["vout"][bond["vout"]]["scriptPubKey"]["pos"], decoded)
        self.restart_node(0, self.extra_args[0] + ["-poslowstakewarning=4000.000001"])
        self.check_readiness(2, 0, ["low_projected_stake"], low_stake=True)
        self.restart_node(0, self.extra_args[0] + ["-poslowstakewarning=4000"])
        self.check_readiness(2, 0, [])
        self.restart_node(0)
        self.check_counts(3, 2, 2)

        self.log.info("The same credential counts apply after PoS activation")
        while node.getblockcount() < 1451:
            node.generatetoaddress(min(100, 1451 - node.getblockcount()), mining)
        assert_equal(node.getposnetworkstats()["bonds"]["immature"]["count"], 3)
        node.generatetoaddress(1, mining)
        stats = node.getposnetworkstats()
        assert_equal(stats["bonds"]["awaiting_activation"]["count"], 2)
        assert_equal(stats["bonds"]["immature"]["count"], 1)
        while node.getblockcount() < 1499:
            node.generatetoaddress(min(100, 1499 - node.getblockcount()), mining)
        stats = node.getposnetworkstats()
        assert_equal(stats["rules"]["next_block_max_bytes"], 8000000)
        self.check_pq_contract()  # Last PoW tip describes the first PQPoS candidate.
        assert_equal(stats["bonds"]["eligible"]["count"], 2)
        tip_time = node.getblockheader(node.getbestblockhash())["time"]
        deadline = tip_time + stats["health"]["thresholds"]["stale_tip_seconds"]
        node.setmocktime(deadline)
        assert_equal(node.getposnetworkstats()["health"]["flags"], [])
        node.setmocktime(deadline + 1)
        assert_equal(node.getposnetworkstats()["health"]["flags"], ["stale_tip"])
        self.timestamp = deadline // 30 * 30
        first_pos = self.stake()
        first_stats = node.getposnetworkstats()
        assert "activation_readiness" not in first_stats
        assert_equal(first_stats["health"]["status"], "ok")
        # The delay deliberately skipped the first six slots of epoch zero.
        assert_equal(first_stats["production"]["missed_slots"], 6)
        self.check_block(first_pos)
        assert_equal(node.getposinfo()["active"], True)
        assert_equal(self.check_finality_protection(), {})
        self.check_counts(3, 2, 2)
        self.log.info("PQ capability context follows rollback across the proof transition")
        node.invalidateblock(first_pos)
        assert_equal(self.check_pq_contract()["chain"]["pos_active"], False)
        node.reconsiderblock(first_pos)
        assert_equal(self.check_pq_contract()["chain"]["pos_active"], True)

        self.log.info("Mature bonds await the delayed snapshot; wall-clock health advances even without blocks")
        self.stake()
        stats = node.getposnetworkstats()
        assert_equal(stats["bonds"]["awaiting_snapshot"]["count"], 1)
        assert_equal(stats["eligible_snapshot"]["bonds"], 2)
        assert_equal(stats["eligible_snapshot"]["largest_bond_percent"], 50)
        assert_equal(stats["eligible_snapshot"]["largest_ten_percent"], 100)
        node.setmocktime(self.timestamp + 4 * 30)
        later = node.getposnetworkstats()
        assert_equal(later["bestblockhash"], stats["bestblockhash"])
        assert_equal(later["bonds"], stats["bonds"])
        assert_equal(later["production"]["tip_slot_lag"], 4)
        assert_equal(later["production"]["missed_slots"], first_stats["production"]["missed_slots"] + 3)
        node.setmocktime(self.timestamp + 121 * 30)
        later = node.getposnetworkstats()
        assert_equal(later["production"]["clock_epoch"], 1)
        assert_equal(later["production"]["clock_epoch_blocks"], 0)
        assert_equal(later["production"]["missed_slots"], later["production"]["completed_slots"])
        node.setmocktime(self.timestamp - 30)
        assert_equal(node.getposnetworkstats()["production"]["clock_behind_tip"], True)
        node.setmocktime(self.timestamp)
        for _ in range(3):
            self.stake(120)
        self.stake()
        stats = node.getposnetworkstats()
        assert_equal(stats["bonds"]["eligible"]["count"], 3)
        assert self.check_finality_protection(), "Checkpoint should be finalized after quorum votes"
        voting = stats["voting"]
        assert_equal(voting["target"]["epoch"], 3)
        assert_equal(voting["eligible_amount"], 6000)
        assert_equal(voting["required_amount"], 4000)
        assert voting["links"]
        assert_equal(voting["best_link_amount"], max(link["amount"] for link in voting["links"]))
        assert_equal(voting["quorum_reached"], voting["best_link_amount"] >= 4000)
        for link in voting["links"]:
            assert_equal(link["quorum_reached"], link["amount"] >= 4000)
        self.check_block(node.getbestblockhash())

        self.log.info("Unbonded credentials stop contributing to active-bond counts")
        checkpoint = first_pos
        self.restart_node(0, self.extra_args[0] + [
            "-mocktime={}".format(self.timestamp),
            "-postrustedcheckpoint=1500:" + checkpoint])
        trusted = node.getposinfo()["trusted_checkpoint"]
        assert_equal(trusted["configured"], True)
        assert_equal(trusted["age_blocks"], node.getblockcount() - 1500)
        assert_equal(trusted["refresh_recommended"], False)
        unbond = node.unbond(bonds[0]["txid"], bonds[0]["vout"])
        self.check_counts(3, 2, 2)
        block = self.check_block(self.stake())
        assert_equal(block["output_stats"]["unbond_outputs_created"], {"count": 1, "amount": 2000})
        unbond_tx = next(tx for tx in block["tx"] if tx["txid"] == unbond["txid"])
        decoded = next(output["scriptPubKey"]["pos"] for output in unbond_tx["vout"]
                       if output["scriptPubKey"].get("pos", {}).get("type") == "unbond")
        assert_equal(decoded["encoded_unlock_height"], unbond["unlock_height"])
        assert_equal(decoded["withdrawal_address"], bonds[0]["withdrawal_address"])
        self.check_counts(2, 1, 2)
        node.unbond(bonds[1]["txid"], bonds[1]["vout"])
        self.stake()
        self.check_counts(1, 1, 1)
        node.unbond(bonds[2]["txid"], bonds[2]["vout"])
        tip = self.stake()
        self.check_counts(0, 0, 0)

        self.log.info("Reorganizations and restart reproduce the same counters")
        metadata = node.getblock(tip)["pos"]
        node.invalidateblock(tip)
        self.check_counts(1, 1, 1)
        orphan = self.check_block(tip)
        assert_equal(orphan["confirmations"], -1)
        assert_equal(orphan["pos"], metadata)
        node.reconsiderblock(tip)
        self.check_counts(0, 0, 0)
        self.restart_node(0, self.extra_args[0] + ["-mocktime={}".format(self.timestamp)])
        self.check_counts(0, 0, 0)
        self.log.info("Network statistics and block decoding do not require a loaded wallet")
        self.restart_node(0, self.extra_args[0] + ["-disablewallet", "-mocktime={}".format(self.timestamp)])
        self.check_counts(0, 0, 0)
        self.check_block(tip)
        assert_raises_rpc_error(-1, "getposnetworkstats", node.getposnetworkstats, True)
        assert "no wallet" in node.help("getpqinfo")
        assert_raises_rpc_error(-1, "getpqinfo", node.getpqinfo, True)


if __name__ == "__main__":
    PoSInfoTest().main()
