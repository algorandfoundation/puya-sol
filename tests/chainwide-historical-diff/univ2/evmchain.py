"""Minimal py-evm driver for the joint replay: contracts at their real mainnet addresses, keyless
senders (SpoofTransaction), and every block mined at a chosen timestamp."""
from __future__ import annotations
from eth.chains.base import MiningChain
from eth.db.atomic import AtomicDB
from eth.vm.forks import CancunVM
from eth.vm.message import Message
from eth.vm.spoof import SpoofTransaction
from eth import constants
from eth_utils import to_wei


_SPOOF_KEY = None
# py-evm derives each pending header's timestamp from max(parent + 1, eth_now()); pin eth_now to the
# replay schedule so no header ever picks up wall-clock time.
import eth._utils.headers as _pyevm_headers
_CLOCK = [0]
_pyevm_headers.eth_now = lambda: _CLOCK[0]


class _SenderSpoof(SpoofTransaction):
    """py-evm spoofs the sender only on unsigned txns, but block building needs the signed shape's
    make_receipt/encode; borrow them from a dummy-signed twin (its signature is never checked)."""
    def __init__(self, unsigned, sender20):
        global _SPOOF_KEY
        if _SPOOF_KEY is None:
            from eth_keys import keys
            _SPOOF_KEY = keys.PrivateKey(b"\x01" * 32)
        super().__init__(unsigned, from_=sender20)
        self._twin = unsigned.as_signed_transaction(_SPOOF_KEY)

    def __getattr__(self, attr):
        if attr == "_twin":
            raise AttributeError(attr)
        try:
            return super().__getattr__(attr)
        except AttributeError:
            return getattr(self._twin, attr)


class SqliteDB:
    """py-evm's key-value store on disk (SQLite): writes buffered and committed in batches, reads through a bounded
    cache, so a long replay's state (and its history) costs disk instead of memory. commit() makes everything
    written so far durable, together with any meta rows (a resume checkpoint)."""
    def __init__(self, path, cache_entries=600_000, batch=50_000):
        import sqlite3
        from collections import OrderedDict
        self.db = sqlite3.connect(path, isolation_level=None)
        self.db.execute("PRAGMA journal_mode=WAL"); self.db.execute("PRAGMA synchronous=NORMAL")
        self.db.execute("CREATE TABLE IF NOT EXISTS kv (k BLOB PRIMARY KEY, v BLOB NOT NULL) WITHOUT ROWID")
        self.db.execute("CREATE TABLE IF NOT EXISTS meta (k TEXT PRIMARY KEY, v TEXT NOT NULL)")
        self.pending, self.deleted, self.cache = {}, set(), OrderedDict()   # cache: least recently used first
        self.cache_entries, self.batch = cache_entries, batch

    def __getitem__(self, key):
        if key in self.pending:
            return self.pending[key]
        if key in self.deleted:
            raise KeyError(key)
        v = self.cache.get(key)
        if v is not None:
            self.cache.move_to_end(key)
            return v
        row = self.db.execute("SELECT v FROM kv WHERE k=?", (key,)).fetchone()
        if row is None:
            raise KeyError(key)
        v = row[0]
        self.cache[key] = v
        if len(self.cache) > self.cache_entries:
            self.cache.popitem(last=False)
        return v

    def __setitem__(self, key, value):
        self.deleted.discard(key); self.pending[key] = value
        self.cache.pop(key, None)
        if len(self.pending) >= self.batch:
            self.commit()

    def __delitem__(self, key):
        self.pending.pop(key, None); self.cache.pop(key, None); self.deleted.add(key)

    def __contains__(self, key):
        try:
            self[key]; return True
        except KeyError:
            return False

    def _exists(self, key):
        return key in self

    def exists(self, key):
        return key in self

    def get(self, key, default=None):
        try:
            return self[key]
        except KeyError:
            return default

    def set(self, key, value):
        self[key] = value

    def delete(self, key):
        del self[key]

    def commit(self, meta=None):
        self.db.execute("BEGIN")
        self.db.executemany("INSERT OR REPLACE INTO kv VALUES (?, ?)", self.pending.items())
        self.db.executemany("DELETE FROM kv WHERE k=?", ((k,) for k in self.deleted))
        for k, v in (meta or {}).items():
            self.db.execute("INSERT OR REPLACE INTO meta VALUES (?, ?)", (k, v))
        self.db.execute("COMMIT")
        # what was just written is what the next blocks read (the trie paths of the live state): keep it warm
        for k, v in self.pending.items():
            self.cache[k] = v
        while len(self.cache) > self.cache_entries:
            self.cache.popitem(last=False)
        self.pending, self.deleted = {}, set()

    def meta(self, k):
        row = self.db.execute("SELECT v FROM meta WHERE k=?", (k,)).fetchone()
        return row[0] if row else None


class Chain:
    def __init__(self, genesis_ts: int, gas_limit: int = 200_000_000, path=None):
        """In memory, or on disk at `path` (SqliteDB). A disk chain with a checkpoint reopens at its saved head."""
        klass = MiningChain.configure(__name__="AaveReplayChain", vm_configuration=((0, CancunVM),), chain_id=1)
        self.kv = SqliteDB(path) if path else None
        base = AtomicDB(self.kv) if self.kv else AtomicDB()
        self.gas_limit = gas_limit
        saved = self.kv.meta("head") if self.kv else None
        if saved:
            # the checkpointed head (the db's own canonical head may be later: writes flush between checkpoints)
            head = klass.get_chaindb_class()(base).get_block_header_by_hash(bytes.fromhex(saved))
            self.chain = klass(base, head)
            self.ts = head.timestamp + 1
            _CLOCK[0] = self.ts
            self.chain.header = self.chain.create_header_from_parent(head).copy(timestamp=self.ts, gas_limit=head.gas_limit)
            self.resumed = True
            return
        genesis = {"difficulty": 0, "gas_limit": gas_limit, "timestamp": genesis_ts, "coinbase": constants.ZERO_ADDRESS,
                   "extra_data": b"", "nonce": b"\x00" * 8, "mix_hash": constants.ZERO_HASH32, "base_fee_per_gas": 0}
        _CLOCK[0] = genesis_ts + 1
        self.chain = klass.from_genesis(base, genesis, {})
        self.chain.header = self.chain.header.copy(timestamp=genesis_ts + 1)
        self.ts = genesis_ts + 1
        self.resumed = False

    def checkpoint(self, meta):
        """Durable state at the last mined block plus the caller's progress (disk chains only)."""
        head = self.chain.get_canonical_head()
        self.kv.commit(dict(meta, head=head.hash.hex()))

    # -- clock --------------------------------------------------------------------------------
    def set_time(self, ts: int):
        """The block being built (and every txn in it) observes `ts`; strictly after the parent."""
        ts = max(int(ts), self.chain.get_canonical_head().timestamp + 1)
        _CLOCK[0] = ts
        # py-evm walks each child header's gas limit down from its parent; pin it
        self.chain.header = self.chain.header.copy(timestamp=ts, gas_limit=self.chain.get_canonical_head().gas_limit)
        self.ts = ts

    def mine(self):
        block = self.chain.mine_block()
        _CLOCK[0] = block.header.timestamp + 1
        self.chain.header = self.chain.header.copy(timestamp=block.header.timestamp + 1, gas_limit=block.header.gas_limit)
        self.ts = block.header.timestamp + 1
        return block

    def compact(self):
        """Drop history: py-evm keeps every trie node, receipt and header ever written in memory. A fresh DB
        receives only the state reachable from the head's root (accounts, their storage tries, their code) and
        the head re-enters as a genesis header (same number and timestamp; no contract reads ancestors)."""
        import rlp
        from eth.constants import BLANK_ROOT_HASH, EMPTY_SHA3, GENESIS_PARENT_HASH
        head = self.chain.get_canonical_head()
        src, dst = self.chain.chaindb.db, AtomicDB()
        def walk(root, on_leaf):
            stack = [root]
            while stack:
                ref = stack.pop()
                if isinstance(ref, list):
                    node = ref
                else:
                    if ref == BLANK_ROOT_HASH or ref == b"" or ref in dst:
                        continue
                    raw = src[ref]; dst[ref] = raw; node = rlp.decode(raw)
                if len(node) == 17:
                    stack.extend(c for c in node[:16] if c != b"")
                    if node[16] != b"":
                        on_leaf(node[16])
                elif len(node) == 2:
                    if node[0][0] >> 4 & 2:
                        on_leaf(node[1])
                    else:
                        stack.append(node[1])
        def account(v):
            _nonce, _bal, storage_root, code_hash = rlp.decode(v)
            walk(storage_root, lambda _: None)
            if code_hash != EMPTY_SHA3 and code_hash not in dst:
                dst[code_hash] = src[code_hash]
        walk(head.state_root, account)
        klass = type(self.chain)
        self.chain = klass.from_genesis_header(dst, head.copy(parent_hash=GENESIS_PARENT_HASH))
        self.chain.header = self.chain.header.copy(timestamp=self.ts, gas_limit=head.gas_limit)

    # -- state --------------------------------------------------------------------------------
    def fund(self, addr: bytes, wei: int = to_wei(10**9, "ether")):
        vm = self.chain.get_vm(self.chain.header)
        vm.state.set_balance(addr, wei); self._commit(vm)

    def _commit(self, vm):
        vm.state.persist()
        self.chain.header = self.chain.header.copy(state_root=vm.state.state_root)

    def create_at(self, addr: bytes, initcode: bytes, sender: bytes, value: int = 0):
        """Run `initcode` as a CREATE whose new address is `addr` (the historical address)."""
        vm = self.chain.get_vm(self.chain.header)
        state = vm.state
        msg = Message(gas=150_000_000, to=constants.CREATE_CONTRACT_ADDRESS, sender=sender, value=value,
                      data=b"", code=initcode, create_address=addr)
        ctx = state.get_transaction_context_class()(gas_price=1, origin=sender)
        comp = state.computation_class.apply_create_message(state, msg, ctx)
        if not comp.is_error:
            self._commit(vm)
        return comp

    def code_at(self, addr: bytes) -> bytes:
        return self.chain.get_vm(self.chain.header).state.get_code(addr)

    # -- calls --------------------------------------------------------------------------------
    def transact(self, sender: bytes, to: bytes, data: bytes, value: int = 0, gas: int = 30_000_000):
        vm = self.chain.get_vm(self.chain.header)
        nonce = vm.state.get_nonce(sender)
        if vm.state.get_balance(sender) < value + gas * 2:
            vm.state.set_balance(sender, value + gas * 2 + to_wei(1000, "ether")); self._commit(vm)
            vm = self.chain.get_vm(self.chain.header)
        tx = vm.create_unsigned_transaction(nonce=nonce, gas_price=1, gas=gas, to=to, value=value, data=data)
        _, receipt, comp = self.chain.apply_transaction(_SenderSpoof(tx, sender))
        return comp

    def evaluate(self, sender: bytes, to: bytes, data: bytes, value: int = 0, gas: int = 30_000_000):
        """Run a transaction on a throwaway copy of the current state: same computation as transact
        (value transfer, logs, output), nothing persisted. For roots that mainnet did not commit."""
        vm = self.chain.get_vm(self.chain.header)
        if vm.state.get_balance(sender) < value + gas * 2:
            vm.state.set_balance(sender, value + gas * 2 + to_wei(1000, "ether"))
        tx = vm.create_unsigned_transaction(nonce=vm.state.get_nonce(sender), gas_price=1, gas=gas, to=to,
                                            value=value, data=data)
        return vm.state.costless_execute_transaction(SpoofTransaction(tx, from_=sender))

    def call(self, to: bytes, data: bytes, sender: bytes = b"\x00" * 20):
        """Read-only call against the current state (not mined)."""
        vm = self.chain.get_vm(self.chain.header)
        tx = vm.create_unsigned_transaction(nonce=vm.state.get_nonce(sender), gas_price=0, gas=30_000_000,
                                            to=to, value=0, data=data)
        return vm.state.costless_execute_transaction(SpoofTransaction(tx, from_=sender))
