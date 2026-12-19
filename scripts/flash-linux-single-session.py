import json

from device_options import ROOT, finish_preflight, flash_options, verify_backup, verify_image

args = flash_options()
root = ROOT
backup = verify_backup(args, first_install=True)
backup_dir = backup.parent
image = root / "output-mosaico/images/s31_full_flash.bin"
verify_image(image, args.candidate_sha256)
finish_preflight(args)

from esptool import cmds
from esptool.targets.esp32s31 import ESP32S31ROM

status_path = root / "logs/flash-linux-single-session.status.json"


def stage(name):
    status_path.write_text(json.dumps({'stage': name}) + '\n')
    print(f'\nSTAGE: {name}', flush=True)


stage('connecting')
esp = ESP32S31ROM(args.port, baud=115200)
try:
    esp.connect(mode='no-reset')
    print(esp.get_chip_description(), flush=True)
    security = esp.get_security_info()
    if security['flags'] != 0 or security['flash_crypt_cnt'] != 0:
        raise RuntimeError('Unexpected security configuration; refusing write')
    cmds.attach_flash(esp)
    stage('verifying_factory_backup_against_device')
    cmds.verify_flash(esp, [(0, str(backup))], flash_size='16MB')
    final_backup = backup_dir / 'factory-nor.bin'
    if final_backup.exists():
        raise RuntimeError('Refusing to overwrite an existing factory backup')
    backup.rename(final_backup)
    (backup_dir / 'SHA256SUMS').write_text(f'{args.backup_sha256}  factory-nor.bin\n')
    (backup_dir / 'backup.status').write_text('verified\n')
    stage('factory_backup_verified_loading_ram_flasher')
    esp = esp.run_stub()
    esp.change_baud(460800)
    cmds.attach_flash(esp)
    stage('writing_linux')
    cmds.write_flash(esp, [(0, str(image))], no_progress=True)
    stage('verifying_linux_against_device')
    cmds.verify_flash(esp, [(0, str(image))])
    (root / 'logs/flash-linux-mosaico.status').write_text('verified\n')
    stage('linux_written_and_verified_waiting_for_normal_power_cycle')
finally:
    esp._port.close()
