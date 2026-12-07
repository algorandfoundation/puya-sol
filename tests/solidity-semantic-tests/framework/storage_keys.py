"""Box-name helpers for storage tests (storage is solc slots in boxes,
docs/storage-format.md)."""

from base64 import b64decode


def app_box_names(harness, app) -> set[str]:
    """The app's box names as algod lists them (base64)."""
    return {box["name"] for box in harness.localnet.algod.application_boxes(app.app_id).get("boxes", [])}


def transient_box_names(harness, app) -> list[bytes]:
    """The app's transient-storage boxes (names starting with b"t")."""
    boxes = harness.localnet.algod.application_boxes(app.app_id).get("boxes", [])
    return [name for name in (b64decode(box["name"]) for box in boxes) if name[:1] == b"t"]
