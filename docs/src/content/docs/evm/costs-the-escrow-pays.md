---
title: "Costs the escrow pays"
description: "The minimum balances the application's escrow pays instead of the caller, and the inner-transaction fees the caller pays."
---

## In short

- The application's escrow, not the caller, pays box minimum balances for storage, any shortfall in the minimum balance of delegate and self-call copies (held by the family creator account), and the funding of each contract it creates with `new`. Inner transactions carry a fee of 0, so the caller pays their fees by overpaying its own transaction's fee.
- A contract created with `new` gets the minimum balance of an account (0.1 Algo, the least any account holds), the deposits its declared storage and the contracts its code creates need, and 4 Algo for what it does after its construction. Every `new` says so in a compiler warning.
- Keep the escrow funded for the storage the contract will grow into. Zeros written to mapping entries, dynamic
  arrays and other hashed storage delete or shrink their boxes, and that minimum balance returns to the escrow.

## Details

What the EVM charges the sender as gas, the application's escrow pays here:
the minimum balance of every box a storage write creates
or grows, the minimum balance of a delegate or self-call copy (the family creator
account holds it while the copy exists; the escrow sends the shortfall when
that account is short, and the deposit is freed when the copy is deleted),
and the funding of every contract it creates (below). A deployment has to
keep its escrow funded for the storage it will grow into. The caller pays only
the fees: its transaction's fee must also cover every inner transaction the call submits (each has fee 0;
under `--ensure-budget __postInit:N` the op-up calls are paid from the application's balance). Storage also gives its deposit back: a zero written to a hashed page
(a cleared mapping entry, a `delete`d struct, an emptied array page) shrinks or
deletes the page's box, and its minimum balance returns to the escrow. The pages
of declared variables keep their words. A word written twice in a row in one block of a
function is stored once, as its later value: the value that is replaced allocates nothing. See [storage
format](../internals/storage-format.md).

## A contract created with `new`

On the EVM, `new C()` moves no value unless `{value: v}` says so. Here the new
application's account must hold a minimum balance before anything can be stored
in it, and nobody else can fund it within the call, so the creating contract's
escrow pays it, right after the create. The amount is computed when the creating
contract is compiled:

| Part | Amount (microAlgos) |
|---|---|
| The minimum balance of an account: the least the new account can hold | 100,000 |
| The page boxes of `C`'s declared variables, each grown to its last declared word (they may be written by any of its functions) | 2,500 + 400 × (32 + 32 × words) per page of 64 words |
| `C`'s published program, when it is a delegatable child (`--delegatable`) | 2,500 + 400 × (15 + the program's length); for a contract that `C` creates in turn, the largest it can publish: 8,192 bytes |
| For each `new D()` in `C`'s code, once: what creating `D` adds to `C`'s minimum balance | 100,000 × (1 + `D`'s extra program pages) + 28,500 per global integer + 50,000 per global byte slice; when `D` is delegatable also 100,000 for its creator account and 100,000 for a helper application that is deleted again |
| For each `new D()` in `C`'s code, once: `D`'s own funding, computed the same way, and a constant `{value: v}` sent with it | as for `C` |
| An allowance for what `C` does after its construction: storage it grows into, copies it creates for self-calls and calls to linked libraries, value it sends | 4,000,000 |

Each `new` site in `C`'s code counts once, whichever function holds it, so a
contract that creates another in a later call can do it once from its own
funding. A site that one call can run more than once (in a loop, in a function
that a loop calls, or in a recursion) is not counted, nor is a `{value: v}` whose
amount is not a constant: the allowance is all `C` has for them.

Everything above the minimum balance of an account is more than the AVM
requires, and it leaves the creating contract's escrow, so every `new` gives a
compiler warning that names each part, and the sites it does not count:

```text
warning: `new Middle` funds Middle's account from this contract's: 100000 microAlgos (the minimum balance of an
account), 28100 for the boxes of its declared variables, the deposits and funding of the contracts it creates, and
4000000 for what it stores, copies or calls after its construction, which no computation covers (Costs the escrow pays).
```

The creating contract needs that amount on top of its own minimum balance, and
its minimum balance also grows by what creating `C` adds to it (as in the table,
for `C`). What `C` does beyond its allowance, such as creating more contracts in
a loop or storing more than 4 Algo of deposits, needs its escrow funded by a
payment to its account.
