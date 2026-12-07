---
title: "Transient storage scope"
description: "Transient storage lasts one application call, not one transaction."
---

## In short

- Transient storage lasts one application call, not one transaction.
- A once-per-transaction guard written in one call is not seen by the next call in the same group.
- Delegate and self-call copies share their caller's transient words.

## Details

Transient storage lives for one application call, not one transaction:
a once-per-transaction guard written in one call does not see itself in the
next call of the same group, and an inner call into another contract sees
that contract's words only for that call. Delegate and self-call copies share
their caller's words (the caller's tag travels in the envelope).
