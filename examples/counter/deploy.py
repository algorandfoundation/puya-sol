# SPDX-License-Identifier: MIT
from pathlib import Path

from algokit_utils import (AlgoAmount, AlgorandClient, AppClient, AppClientMethodCallParams, AppClientParams,
                           AppCreateParams, PaymentParams)

out = Path("out")
algorand = AlgorandClient.from_environment()  # LocalNet unless ALGOD_SERVER etc. are set
deployer = algorand.account.localnet_dispenser()

# 1. Create the application from the compiled programs (no constructor runs yet).
created = algorand.send.app_create(AppCreateParams(
    sender=deployer.address,
    approval_program=(out / "Counter.approval.bin").read_bytes(),
    clear_state_program=(out / "Counter.clear.bin").read_bytes(),
    schema={"global_ints": 1, "global_byte_slices": 0, "local_ints": 0, "local_byte_slices": 0},
))
app = AppClient(AppClientParams(
    app_spec=(out / "Counter.arc56.json").read_text(),
    algorand=algorand,
    app_id=created.app_id,
    default_sender=deployer.address,
))

# 2. Fund the application account: storage lives in boxes, which need a minimum balance.
algorand.send.payment(PaymentParams(
    sender=deployer.address, receiver=app.app_address, amount=AlgoAmount.from_algo(1)))

# 3. Run the constructor: `constructor(uint256 start)` becomes `__postInit(uint256)`.
app.send.call(AppClientMethodCallParams(method="__postInit", args=[5]))

# 4. Call it.
result = app.send.call(AppClientMethodCallParams(method="increment", args=[2]))
print("increment(2) ->", result.abi_return)
print("count() ->", app.send.call(AppClientMethodCallParams(method="count")).abi_return)
print("owner() ->", app.send.call(AppClientMethodCallParams(method="owner")).abi_return)
print("deployer ->", deployer.address)
