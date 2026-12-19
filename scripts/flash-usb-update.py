import json

from device_options import (
    ROOT, NOR_BYTES, finish_preflight, flash_options, staged_candidate, verify_backup, verify_image,
)

args = flash_options(incremental=True)
root = ROOT
verify_backup(args)
plan, candidate, manifest = staged_candidate(args)
image = candidate / "s31_full_flash.bin"
full = verify_image(image, args.candidate_sha256)
slots = {
    'esp32s31-mosaico-v1.2-usb.dtb': (0x300000, 0x500000),
    'xipImage': (0x500000, 0xC00000),
    'rootfs.cramfs': (0xC00000, 0x1000000),
}
changed = {name for name, _ in plan["parts"]}
if not changed or len(changed) != len(plan["parts"]) or not changed <= slots.keys():
    raise SystemExit("Empty, duplicate or unsupported flash slots")

parts = []
erased = []
for name, offset in plan["parts"]:
    start, end = slots[name]
    part = candidate / name
    expected = manifest[name]
    if offset != start or offset != int(expected["offset"], 16):
        raise SystemExit(f"Wrong offset for {name}")
    data = verify_image(part, expected["sha256"])
    if len(data) > end - start or data != full[start:start + len(data)]:
        raise SystemExit(f"Invalid or inconsistent slot: {name}")
    erased.append((start, start + ((len(data) + 4095) & ~4095)))
    parts.append((offset, str(part)))

if "rootfs.cramfs" in changed and not args.previous_candidate:
    raise SystemExit("Rootfs updates require --previous-candidate")
previous_image = None
if args.previous_candidate:
    previous = args.previous_candidate.resolve()
    if previous.parent != (root / "checks").resolve():
        raise SystemExit("Previous candidate must be under checks/")
    previous_image = previous / "s31_full_flash.bin"
    previous_manifest = json.loads((previous / "usb-image-manifest.json").read_text())
    previous_hash = previous_manifest["s31_full_flash.bin"]["sha256"]
    if previous.name != "usb-candidate-" + previous_hash[:12]:
        raise SystemExit("Previous candidate directory does not match its digest")
    before = verify_image(previous_image, previous_hash).ljust(NOR_BYTES, b"\xff")
    after = full.ljust(NOR_BYTES, b"\xff")
    cursor = 0
    for start, end in sorted(erased):
        if before[cursor:start] != after[cursor:start]:
            raise SystemExit("Unplanned flash changes outside the selected slots")
        cursor = end
    if before[cursor:len(full)] != after[cursor:len(full)]:
        raise SystemExit("Unplanned flash changes after the selected slots")

finish_preflight(args)

from esptool import cmds
from esptool.targets.esp32s31 import ESP32S31ROM

esp = ESP32S31ROM(args.port, baud=115200)
try:
    esp.connect(mode='no-reset')
    security = esp.get_security_info()
    if security["flags"] != 0 or security["flash_crypt_cnt"] != 0:
        raise RuntimeError("Unexpected security configuration; refusing write")
    esp = esp.run_stub()
    esp.change_baud(460800)
    cmds.attach_flash(esp)
    if previous_image is not None:
        print('Verifying previous firmware before updating the requested slots', flush=True)
        cmds.verify_flash(esp, [(0, str(previous_image))])
    cmds.write_flash(esp, parts, no_progress=True)
    cmds.verify_flash(esp, [(0, str(image))])
    (root / 'logs/flash-usb-update-verified.json').write_text(json.dumps(plan) + '\n')
    print('USB update and full image verification passed', flush=True)
finally:
    esp._port.close()
