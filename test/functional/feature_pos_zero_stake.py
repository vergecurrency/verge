#!/usr/bin/env python3
"""Regtest: cross PoS activation with no mature bond, or only an immature one."""
from test_framework.test_framework import VergeTestFramework

class ZeroStake(VergeTestFramework):
    def add_options(self, parser):
        parser.add_argument("--late-bond", action="store_true")
    def set_test_params(self):
        self.num_nodes = 1
        self.setup_clean_chain = True
        self.rpc_timewait = 300
        self.act = 5000
        self.extra_args = [["-posactivationheight={}".format(self.act), "-without-tor"]]
    def try_rpc(self, name, f):
        try:
            r = f(); self.log.info("%s -> OK %s", name, str(r)[:200]); return True
        except Exception as e:
            self.log.info("%s -> REJECTED %s", name, str(e)[:200]); return False
    def run_test(self):
        n = self.nodes[0]
        n.backupwallet(self.options.tmpdir + "/k.dat")
        a = n.getnewaddress("m", "legacy")
        def mine(c):
            while c:
                b = min(c, 100); n.generatetoaddress(b, a); c -= b
        late = self.options.late_bond
        mine(self.act - 1 - (20 if late else 0))
        if late:
            b = n.createbond(1000); self.log.info("late bond at tip %d: %s", n.getblockcount(), b["txid"]); mine(20)
        i = n.getposinfo()
        self.log.info("tip %d next=%s tracked=%s snapshot=%s", n.getblockcount(), i["next_block_proof"], i["tracked_bonds"], i.get("eligible_snapshot"))
        t = n.getblockheader(n.getbestblockhash())["time"]
        t0 = (t // 30 + 1) * 30
        made = 0
        for k in list(range(0, 40)) + [120, 240, 241, 360, 480, 1200, 2880, 20160, 86400]:
            n.setmocktime(t0 + 30 * k)
            try:
                n.generatestake(); made += 1
            except Exception as e:
                last = str(e)
        self.log.info("PoS blocks made: %d, last error: %s", made, last[:200] if made == 0 else "-")
        self.try_rpc("mine PoW block", lambda: n.generatetoaddress(1, a))
        self.try_rpc("create new bond", lambda: n.createbond(1000))
        for k in (86401, 86500, 172800):
            n.setmocktime(t0 + 30 * k); self.try_rpc("stake later slot %d" % k, n.generatestake)
        self.log.info("FINAL height %d (activation %d)", n.getblockcount(), self.act)

if __name__ == '__main__':
    ZeroStake().main()
