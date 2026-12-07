# `builder/router/`: The entry of a call

- `SelectorRouter`: the approval program's tail: the ARC-4 router (Puya builds its method table), the bare and
  default (receive, fallback) routes, and `msg.data`.
- `RouterConditions`, `LifecycleRoutes`: the conditions a route checks; the lifecycle routes `__postInit` and
  `__provisionChildProg` (names, parameter types, EVM signatures and selectors).
- `ConstructorWirePlan`: how the constructor's arguments reach `__postInit` in each profile.

Includes only the folders listed before it in the table of `src/README.md`; `ctest` checks it
(`tests/cmake/IncludeDirectionTest.cmake`).
