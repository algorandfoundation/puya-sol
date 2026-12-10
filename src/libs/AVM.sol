// SPDX-License-Identifier: MIT
pragma solidity ^0.8.20;

/// AVM standard library — Solidity surface for Algorand-native primitives.
///
/// These libraries are recognised by the puya-sol compiler and replaced at
/// call-resolution time with the corresponding AVM intrinsic / inner-txn /
/// transaction-field opcodes. Bodies revert as a safety net so accidental
/// EVM use fails fast.
///
/// Layout:
///   library Asset   — ASA ops (create / opt-in / transfer / freeze / destroy
///                     + holding & params reads)
///   library Crypto  — Hash + signature verify (sha512_256, sha3_256,
///                     ed25519, falcon, vrf). Solidity's keccak256()
///                     and sha256() builtins map natively, no wrapper needed.
///   library Group   — Atomic-group txn access (size, gtxn fields)
///   library Txn     — Current-txn field reads (sender, fee, note, etc.)
///   library Global  — Global params (current app id/address, group id,
///                     opcode budget, latest timestamp)
///   library Account — An account's balance and minimum balance
///   library Bits    — Native AVM bit length
///   library Scratch — Current/group transaction scratch access
///   contract LogicSig — marker base: compile this contract to a stateless
///                     logic-signature program instead of a stateful app
///   library ARC4    — Explicit ARC4 value encoding and decoding envelopes

/// @title LogicSig
/// @dev Inherit this marker to compile a contract as an AVM **logic signature**
///      (stateless program) instead of a stateful application. Mark the single
///      entry function with the `logicsig` modifier; its body becomes the lsig
///      program and MUST return bool (true = approve). Its parameters are the
///      transaction's arguments, ARC-4 encoded: parameter i is argument i, and a
///      missing argument or one of the wrong length fails the program. Logic sigs have an opcode
///      budget separate from app calls (20,000 per transaction of the group,
///      pooled across the group), execute before their
///      transaction, and CANNOT use application-only opcodes and fields (group
///      scratch via gload, app state, boxes, logs, balances, inner transactions,
///      Round, LatestTimestamp, ...) — Puya refuses them.
abstract contract LogicSig {
    modifier logicsig() {
        _;
    }
}

/// Explicit ARC4 value codec.
///
/// These functions are compiler-recognised envelopes rather than ordinary
/// runtime calls. The inner `abi.encode` and outer `abi.decode` provide stock
/// Solidity with the value/type lists while puya-sol emits ARC4 bytes:
///
///     bytes memory wire = ARC4.encode(abi.encode(valueA, valueB));
///     (uint16 a, address b) =
///         abi.decode(ARC4.decode(wire), (uint16, address));
///
/// `abi.encode` does not execute in the first form, and `ARC4.decode` does not
/// execute in the second. Calling either function in another shape is rejected
/// by puya-sol. ARC4 integer widths follow the resolved Solidity types, so cast
/// numeric literals when a particular wire width is required. The reverting
/// bodies make accidental EVM use fail fast.
library ARC4 {
    function encode(bytes memory typeEnvelope)
        internal pure returns (bytes memory)
    {
        typeEnvelope;
        require(false, "ARC4.encode: requires puya-sol");
    }

    function decode(bytes memory data)
        internal pure returns (bytes memory)
    {
        data;
        require(false, "ARC4.decode: requires puya-sol");
    }
}

/// Every function below that changes an asset or a holding (create, destroy, optIn,
/// freeze, transfer) submits one inner transaction with fee 0: the outer
/// transaction pays it through fee pooling. Amounts are uint64, as on the AVM.
library Asset {
    // ─── ASA: configuration ──────────────────────────────────────────────

    /// Create a new ASA owned and clawback-controlled by the contract.
    /// Returns the new ASA's id.
    function create(
        uint64 total,
        uint8 decimals,
        string memory name,
        string memory symbol
    ) internal returns (uint64) {
        total; decimals; name; symbol;
        require(false, "Asset.create: requires puya-sol");
    }

    /// As above, but create the ASA `default_frozen` — every holder is frozen on
    /// opt-in, so units can only move via the contract's clawback (the Smart ASA /
    /// ARC-20 tamper-proofing pattern). The contract is still all four ASA roles.
    function create(
        uint64 total,
        uint8 decimals,
        string memory name,
        string memory symbol,
        bool defaultFrozen
    ) internal returns (uint64) {
        total; decimals; name; symbol; defaultFrozen;
        require(false, "Asset.create: requires puya-sol");
    }

    /// Permanently destroy `assetId`. The asset's creator must hold all its
    /// units, and this contract must be the asset's manager.
    function destroy(uint64 assetId) internal {
        assetId;
        require(false, "Asset.destroy: requires puya-sol");
    }

    /// Opt this contract into `assetId`. Required before receiving any units.
    function optIn(uint64 assetId) internal {
        assetId;
        require(false, "Asset.optIn: requires puya-sol");
    }

    /// Set `holder`'s freeze state for `assetId`.
    function freeze(uint64 assetId, address holder, bool frozen) internal {
        assetId; holder; frozen;
        require(false, "Asset.freeze: requires puya-sol");
    }

    // ─── ASA: transfers ──────────────────────────────────────────────────

    /// Move `amount` of `assetId` from `from` to `to`: a clawback when this
    /// contract is the asset's clawback (also from itself, so frozen holders
    /// can receive), else a plain send, which needs `from == address(this)`.
    /// Reverts if either party has not opted in.
    function transfer(
        uint64 assetId,
        address from,
        address to,
        uint64 amount
    ) internal {
        assetId; from; to; amount;
        require(false, "Asset.transfer: requires puya-sol");
    }

    // ─── ASA: reads ──────────────────────────────────────────────────────

    /// Read `holder`'s balance of `assetId`. Returns 0 if not opted in.
    function balance(address holder, uint64 assetId)
        internal view returns (uint64)
    {
        holder; assetId;
        require(false, "Asset.balance: requires puya-sol");
    }

    /// Read total supply of `assetId`.
    function totalSupply(uint64 assetId) internal view returns (uint64) {
        assetId;
        require(false, "Asset.totalSupply: requires puya-sol");
    }

    /// Read decimals of `assetId` (0..19).
    function decimals(uint64 assetId) internal view returns (uint8) {
        assetId;
        require(false, "Asset.decimals: requires puya-sol");
    }

    /// Read unit-name of `assetId` (Solidity `symbol()` analogue).
    function unitName(uint64 assetId) internal view returns (string memory) {
        assetId;
        require(false, "Asset.unitName: requires puya-sol");
    }

    /// Read display-name of `assetId` (Solidity `name()` analogue).
    function name(uint64 assetId) internal view returns (string memory) {
        assetId;
        require(false, "Asset.name: requires puya-sol");
    }
}

/// Hash + signature verification primitives.
library Crypto {
    /// SHA-512/256 hash. AVM-native; differs from EVM's keccak256. Opcode cost 45.
    function sha512_256(bytes memory data) internal pure returns (bytes32) {
        data;
        require(false, "Crypto.sha512_256: requires puya-sol");
    }

    /// SHA-3-256 hash (Keccak with SHA-3 padding). AVM-native. Opcode cost 130.
    function sha3_256(bytes memory data) internal pure returns (bytes32) {
        data;
        require(false, "Crypto.sha3_256: requires puya-sol");
    }

    /// Verify an Ed25519 signature over the raw `data` bytes (`ed25519verify_bare`,
    /// not `ed25519verify`, which signs "ProgData" ++ the program's hash ++ data).
    /// `signature` is 64 bytes, `pubKey` is 32 bytes; other lengths fail the call.
    /// Opcode cost 1,900 (one application call has 700).
    function ed25519VerifyBare(
        bytes memory data,
        bytes memory signature,
        bytes memory pubKey
    ) internal pure returns (bool) {
        data; signature; pubKey;
        require(false, "Crypto.ed25519VerifyBare: requires puya-sol");
    }

    /// Verify a deterministic Falcon-1024 signature over `data`. AVM v12+.
    /// `signature` is compressed-format, at most 1,423 bytes; `pubKey` is 1,793 bytes,
    /// and a key of another length fails the call. Opcode cost 1,700.
    function falconVerify(
        bytes memory data,
        bytes memory signature,
        bytes memory pubKey
    ) internal pure returns (bool) {
        data; signature; pubKey;
        require(false, "Crypto.falconVerify: requires puya-sol");
    }

    /// Verify Algorand VRF proof. Returns (vrf_output, is_valid).
    /// ECVRF-ED25519-SHA512-Elligator2 (IETF draft-irtf-cfrg-vrf-03): `proof` is
    /// 80 bytes, `pubKey` 32 bytes, the output 64 bytes; other lengths fail the call.
    /// Opcode cost 5,700.
    function vrfVerify(
        bytes memory message,
        bytes memory proof,
        bytes memory pubKey
    ) internal pure returns (bytes memory, bool) {
        message; proof; pubKey;
        require(false, "Crypto.vrfVerify: requires puya-sol");
    }
}

/// Atomic-group transaction inspection.
library Group {
    /// Number of transactions in the current group (1 for stand-alone txn).
    function size() internal view returns (uint64) {
        require(false, "Group.size: requires puya-sol");
    }

    /// Sender of group txn at `idx`. A compile error under
    /// --contract-abi evm, where an address is a 160-bit identity and an Algorand
    /// account has none.
    function txnSender(uint64 idx) internal view returns (address) {
        idx;
        require(false, "Group.txnSender: requires puya-sol");
    }

    /// Receiver of payment txn at `idx`; the zero address if not a payment. A compile error under
    /// --contract-abi evm, where an address is a 160-bit identity and an Algorand
    /// account has none.
    function txnReceiver(uint64 idx) internal view returns (address) {
        idx;
        require(false, "Group.txnReceiver: requires puya-sol");
    }

    /// Amount (microAlgos) of payment txn at `idx`; 0 if not a payment
    /// (see txnAssetAmount for axfer).
    function txnAmount(uint64 idx) internal view returns (uint64) {
        idx;
        require(false, "Group.txnAmount: requires puya-sol");
    }

    /// Asset receiver of axfer at `idx`. A compile error under
    /// --contract-abi evm, where an address is a 160-bit identity and an Algorand
    /// account has none.
    function txnAssetReceiver(uint64 idx) internal view returns (address) {
        idx;
        require(false, "Group.txnAssetReceiver: requires puya-sol");
    }

    /// Asset amount of axfer at `idx`.
    function txnAssetAmount(uint64 idx) internal view returns (uint64) {
        idx;
        require(false, "Group.txnAssetAmount: requires puya-sol");
    }

    /// Asset id (xferAsset) of axfer at `idx`.
    function txnAssetId(uint64 idx) internal view returns (uint64) {
        idx;
        require(false, "Group.txnAssetId: requires puya-sol");
    }

    /// Application id called by app-call txn at `idx`.
    function txnApplicationId(uint64 idx) internal view returns (uint64) {
        idx;
        require(false, "Group.txnApplicationId: requires puya-sol");
    }

    /// Fee (microAlgos) of txn at `idx`.
    function txnFee(uint64 idx) internal view returns (uint64) {
        idx;
        require(false, "Group.txnFee: requires puya-sol");
    }

    /// Type enum of txn at `idx` (0=unknown, 1=pay, 2=keyreg, 3=acfg, 4=axfer,
    /// 5=afrz, 6=appl).
    function txnTypeEnum(uint64 idx) internal view returns (uint64) {
        idx;
        require(false, "Group.txnTypeEnum: requires puya-sol");
    }

    /// RekeyTo of txn at `idx`: the sender's new authorizing address, the zero
    /// address if the txn does not rekey. A compile error under --contract-abi evm,
    /// where an address is a 160-bit identity and an Algorand account has none.
    function txnRekeyTo(uint64 idx) internal view returns (address) {
        idx;
        require(false, "Group.txnRekeyTo: requires puya-sol");
    }

    /// CloseRemainderTo of payment txn at `idx`: the account that receives the
    /// sender's remaining Algos when the payment closes the account, else the zero
    /// address. A compile error under --contract-abi evm, where an address is a
    /// 160-bit identity and an Algorand account has none.
    function txnCloseRemainderTo(uint64 idx) internal view returns (address) {
        idx;
        require(false, "Group.txnCloseRemainderTo: requires puya-sol");
    }

    /// AssetCloseTo of axfer at `idx`: the account that receives the sender's
    /// remaining units when the transfer closes the holding, else the zero address.
    /// A compile error under --contract-abi evm, where an address is a 160-bit
    /// identity and an Algorand account has none.
    function txnAssetCloseTo(uint64 idx) internal view returns (address) {
        idx;
        require(false, "Group.txnAssetCloseTo: requires puya-sol");
    }
}

/// Current-transaction field reads.
library Txn {
    /// Transaction sender (caller). Under --contract-abi evm it is msg.sender: an
    /// exact 160-bit identity, and reading it for an Algorand account reverts.
    function sender() internal view returns (address) {
        require(false, "Txn.sender: requires puya-sol");
    }

    /// Fee paid by this txn (microAlgos).
    function fee() internal view returns (uint64) {
        require(false, "Txn.fee: requires puya-sol");
    }

    /// First-valid round.
    function firstValid() internal view returns (uint64) {
        require(false, "Txn.firstValid: requires puya-sol");
    }

    /// Last-valid round.
    function lastValid() internal view returns (uint64) {
        require(false, "Txn.lastValid: requires puya-sol");
    }

    /// Free-form note, at most 4,096 bytes (consensus v42); each byte past 1,024
    /// adds to the fee.
    function note() internal view returns (bytes memory) {
        require(false, "Txn.note: requires puya-sol");
    }

    /// 32-byte lease value.
    function lease() internal view returns (bytes32) {
        require(false, "Txn.lease: requires puya-sol");
    }

    /// Type enum (see Group.txnTypeEnum for values).
    function typeEnum() internal view returns (uint64) {
        require(false, "Txn.typeEnum: requires puya-sol");
    }

    /// Index within atomic group; 0 for stand-alone.
    function groupIndex() internal view returns (uint64) {
        require(false, "Txn.groupIndex: requires puya-sol");
    }

    /// 32-byte computed txn id.
    function id() internal view returns (bytes32) {
        require(false, "Txn.id: requires puya-sol");
    }

    /// Sender's new AuthAddr (rekey target), zero if no rekey. A compile error under
    /// --contract-abi evm, where an address is a 160-bit identity and an Algorand
    /// account has none.
    function rekeyTo() internal view returns (address) {
        require(false, "Txn.rekeyTo: requires puya-sol");
    }

    /// CloseRemainderTo: the account that receives the sender's remaining Algos when
    /// this payment closes the account, else the zero address. A compile error under
    /// --contract-abi evm, where an address is a 160-bit identity and an Algorand
    /// account has none.
    function closeRemainderTo() internal view returns (address) {
        require(false, "Txn.closeRemainderTo: requires puya-sol");
    }

    /// AssetCloseTo: the account that receives the sender's remaining units when
    /// this asset transfer closes the holding, else the zero address. A compile
    /// error under --contract-abi evm, where an address is a 160-bit identity and an
    /// Algorand account has none.
    function assetCloseTo() internal view returns (address) {
        require(false, "Txn.assetCloseTo: requires puya-sol");
    }

    /// `txn ApplicationID`: the application this transaction calls, 0 in a create
    /// transaction or one that calls no application. A contract never reads it in
    /// its create transaction (construction that reads the transaction runs in
    /// `__postInit`, a later call), so there it is Global.currentApplicationId().
    /// A LogicSig reads the transaction it approves; a --delegatable copy, the
    /// storage application's.
    function applicationId() internal view returns (uint64) {
        require(false, "Txn.applicationId: requires puya-sol");
    }

    /// OnCompletion enum (0=NoOp, 1=OptIn, 2=CloseOut, 3=ClearState,
    /// 4=UpdateApplication, 5=DeleteApplication).
    function onCompletion() internal view returns (uint64) {
        require(false, "Txn.onCompletion: requires puya-sol");
    }

    /// Number of app-call args.
    function numAppArgs() internal view returns (uint64) {
        require(false, "Txn.numAppArgs: requires puya-sol");
    }

    /// App-call arg `i` (0-indexed).
    function appArg(uint64 i) internal view returns (bytes memory) {
        i;
        require(false, "Txn.appArg: requires puya-sol");
    }
}

/// Global / protocol-level reads.
library Global {
    /// Current application id (`global CurrentApplicationID`).
    function currentApplicationId() internal view returns (uint64) {
        require(false, "Global.currentApplicationId: requires puya-sol");
    }

    /// Current application address (`global CurrentApplicationAddress`). Under
    /// --contract-abi evm it is address(this), the application's 160-bit address.
    function currentApplicationAddress() internal view returns (address) {
        require(false, "Global.currentApplicationAddress: requires puya-sol");
    }

    /// Address of the account that created this application (`global CreatorAddress`). A compile error under
    /// --contract-abi evm, where an address is a 160-bit identity and an Algorand
    /// account has none.
    /// Immutable for the life of the app; the canonical owner/admin for access control.
    function creatorAddress() internal view returns (address) {
        require(false, "Global.creatorAddress: requires puya-sol");
    }

    /// 32-byte group id of the current atomic group.
    function groupId() internal view returns (bytes32) {
        require(false, "Global.groupId: requires puya-sol");
    }

    /// Latest-block timestamp (Unix seconds). Same as Solidity's
    /// `block.timestamp` but exposed here for explicit-stdlib style.
    function latestTimestamp() internal view returns (uint64) {
        require(false, "Global.latestTimestamp: requires puya-sol");
    }

    /// Current round (Solidity `block.number` analogue).
    function round() internal view returns (uint64) {
        require(false, "Global.round: requires puya-sol");
    }

    /// Remaining cost opcodes in this program can spend (`global OpcodeBudget`).
    function opcodeBudget() internal view returns (uint64) {
        require(false, "Global.opcodeBudget: requires puya-sol");
    }

    /// Application id of the application that called this one by an inner
    /// transaction; 0 when this application call is top level.
    function callerApplicationId() internal view returns (uint64) {
        require(false, "Global.callerApplicationId: requires puya-sol");
    }
}

/// Account reads (`balance`, `min_balance`). A non-zero `account` whose first 24 bytes are zero names an
/// application: the read is of its escrow, and it fails ("account application does not exist") when no application
/// has that id. Under --contract-abi evm another 160-bit identity E reads its xchain account A(E).
library Account {
    /// Minimum-balance requirement for `account` (microAlgos); an application's address reads its escrow.
    function minBalance(address account) internal view returns (uint64) {
        account;
        require(false, "Account.minBalance: requires puya-sol");
    }

    /// Algo balance of `account` (microAlgos); an application's address reads its escrow.
    function balance(address account) internal view returns (uint64) {
        account;
        require(false, "Account.balance: requires puya-sol");
    }
}

/// @title Bits
/// @dev Bit-twiddling backed by native AVM opcodes. puya-sol recognises the
/// resolved stdlib declaration and lowers it directly to AVM `bitlen`; the
/// fail-fast body keeps this file valid under pre-Osaka Solidity frontends.
///
/// The EVM has no bit-length / count-leading-zeros opcode (pre-Osaka), so EVM
/// libraries hand-roll most/least-significant-bit with a 256-bit binary search
/// + a de Bruijn byte table — which lowers to many byte-array ops on the AVM.
/// `bitLength` is one opcode.
library Bits {
    /// Bit length of x: index of the highest set bit + 1, or 0 when x == 0.
    /// msb(x) = bitLength(x) - 1; lsb(x) = bitLength(x & -x) - 1.
    function bitLength(uint256 x) internal pure returns (uint64) {
        x;
        require(false, "Bits.bitLength: requires puya-sol");
    }
}

/// @dev Integer arithmetic backed by native AVM opcodes. puya-sol recognises the
/// resolved stdlib declaration and lowers it directly to AVM `bsqrt` / `sqrt`.
///
/// The EVM has no square-root opcode, so EVM libraries hand-roll it (a Babylonian
/// loop, as in Uniswap V2 and OpenZeppelin Math.sqrt), which costs thousands of
/// opcodes on the AVM. Each function here is one opcode. Not named Math, so that
/// `import "libs/AVM.sol"` does not collide with a project's own Math library.
library IntMath {
    /// Integer square root: the largest r with r * r <= x. AVM `bsqrt`, opcode cost 40.
    function sqrt(uint256 x) internal pure returns (uint256) {
        x;
        require(false, "IntMath.sqrt: requires puya-sol");
    }

    /// Integer square root of a uint64: the largest r with r * r <= x. AVM `sqrt`, opcode cost 4.
    function sqrt64(uint64 x) internal pure returns (uint64) {
        x;
        require(false, "IntMath.sqrt64: requires puya-sol");
    }
}

/// @title Scratch
/// @dev AVM scratch space: 256 slots per transaction, ephemeral (cleared after
/// the txn), and a LATER txn in the same atomic group can READ (not write) the
/// slots of an EARLIER application call via `gload`. This is the AVM analogue of EVM transient
/// storage (TSTORE), but scoped to the group — perfect for flash-accounting
/// deltas that must net to zero across a group of top-level calls and then
/// vanish. There is NO Yul/EVM equivalent (EVM "scratch" is memory 0x00-0x40,
/// unrelated), so these are stub bodies that puya-sol intercepts by their
/// validated declaration in the canonical libs/AVM.sol source unit
/// (AsaIntrinsics): store->`stores`, loadSelf->`loads`,
/// load->`gloadss`.
///
/// NOTE: store/loadSelf/load are uint64-valued (slots default to 0); wider
/// values go through the bytes variants below.
///
/// Use slots 11..20: they are reserved for this API, the same in every contract,
/// so `load` reads another application's values by number. The API does not
/// check slot numbers, and every other slot may hold the compiler's or the
/// backend's state: 0 (call results), 1 (MSIZE when tracked), 2..7 (the
/// `--delegatable` execution context: storage app, code app, escrow,
/// msg.sender, msg.value, caller app), 8 (the constructing flag), 9..10 (the
/// re-entry frame depth and chain), 21 (the transient cleanup flag), the top N
/// slots for memory pages (N = `--evm-memory-slots`, 5 by default) and the
/// slots the backend allocates. `store`/`storeBytes` there overwrites that state.
/// `loadBytesSelf` of a slot that holds a uint64 (or was never written as bytes)
/// aborts rather than returning empty bytes.
library Scratch {
    /// Store `value` into THIS txn's scratch slot `slot`.
    function store(uint64 slot, uint64 value) internal {
        slot; value;
        require(false, "Scratch.store: requires puya-sol");
    }

    /// Read THIS txn's scratch slot `slot` (0 if never written).
    function loadSelf(uint64 slot) internal view returns (uint64) {
        slot;
        require(false, "Scratch.loadSelf: requires puya-sol");
    }

    /// Read scratch slot `slot` of group txn `groupIndex`, which must be an
    /// application call earlier in the group (`groupIndex` below this txn's group
    /// index); otherwise the read fails. 0 if that txn never wrote the slot.
    function load(uint64 groupIndex, uint64 slot) internal view returns (uint64) {
        groupIndex; slot;
        require(false, "Scratch.load: requires puya-sol");
    }

    // ── bytes-valued variants ──
    // Scratch slots hold either a uint64 or a bytes value. The bytes variants let
    // a slot carry an arbitrary blob (e.g. a list of (currency, delta) entries for
    // multi-currency flash accounting). A slot never written holds uint64 0, not
    // empty bytes (see the library note above).

    /// Store a bytes blob into THIS txn's scratch slot `slot`.
    function storeBytes(uint64 slot, bytes memory value) internal {
        slot; value;
        require(false, "Scratch.storeBytes: requires puya-sol");
    }

    /// Read THIS txn's scratch slot `slot` as bytes (it must hold bytes).
    function loadBytesSelf(uint64 slot) internal view returns (bytes memory) {
        slot;
        require(false, "Scratch.loadBytesSelf: requires puya-sol");
    }

    /// Read group txn `groupIndex`'s scratch slot `slot` as bytes (must be an
    /// earlier application call that wrote the slot as bytes).
    function loadBytes(uint64 groupIndex, uint64 slot) internal view returns (bytes memory) {
        groupIndex; slot;
        require(false, "Scratch.loadBytes: requires puya-sol");
    }
}
