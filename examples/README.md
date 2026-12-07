# Examples

| Folder | What it shows |
|---|---|
| [`counter/`](counter/) | A contract with a constructor, two state variables and an event, and the script that deploys and calls it on LocalNet. [Your first contract](../docs/src/content/docs/getting-started/first-contract.md) walks through it. |

## Running the counter

From the repository root, with the compiler [built](../docs/src/content/docs/getting-started/building.md) and
LocalNet started (`algokit localnet start`):

```bash
build/puya-sol --source examples/counter/Counter.sol --output-dir out --puya-path puya/.venv/bin/puya
python3 examples/counter/deploy.py
```

```text
increment(2) -> 7
count() -> 7
owner() -> <your deployer address>
deployer -> <your deployer address>
```

The script needs the client packages: `python3 -m pip install "algokit-utils>=4,<5" py-algorand-sdk`.

The files in this folder are under the MIT License ([`LICENSES/MIT.txt`](../LICENSES/MIT.txt)); the compiler itself
is under the GNU General Public License ([`NOTICE.md`](../NOTICE.md)).
