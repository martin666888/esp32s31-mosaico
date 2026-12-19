import json

from device_options import ROOT, finish_preflight, flash_options, staged_candidate, verify_backup, verify_image

args = flash_options()
root = ROOT
verify_backup(args)
plan, images, manifest = staged_candidate(args)
image = images / "s31_full_flash.bin"
verify_image(image, args.candidate_sha256)
if (root / "logs/build-usb.status").read_text().strip() != "complete":
    raise SystemExit("The USB build is incomplete")
finish_preflight(args)

from esptool import cmds
from esptool.targets.esp32s31 import ESP32S31ROM


def stage(name):
    (root / 'logs/flash-usb.status.json').write_text(json.dumps({'stage': name}) + '\n')
    print('\nSTAGE: ' + name, flush=True)


stage('connecting')
esp = ESP32S31ROM(args.port, baud=115200)
try:
    esp.connect(mode='no-reset')
    print(esp.get_chip_description(), flush=True)
    security = esp.get_security_info()
    if security['flags'] != 0 or security['flash_crypt_cnt'] != 0:
        raise RuntimeError('Unexpected security configuration')
    esp = esp.run_stub()
    esp.change_baud(460800)
    cmds.attach_flash(esp)
    stage('writing_usb_linux')
    cmds.write_flash(esp, [(0, str(image))], no_progress=True)
    stage('verifying_usb_linux')
    cmds.verify_flash(esp, [(0, str(image))])
    stage('verified_waiting_for_normal_power_cycle')
finally:
    esp._port.close()
