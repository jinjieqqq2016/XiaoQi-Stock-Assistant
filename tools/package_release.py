"""Stage the five IDF images for GitHub Pages and the downloadable release."""
import hashlib
import json
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED

root = Path(__file__).resolve().parents[1]
build = root / 'build'
site = root / 'docs' / 'firmware'
project = json.loads((build / 'project_description.json').read_text(encoding='utf8'))
args = json.loads((build / 'flasher_args.json').read_text(encoding='utf8'))
version = project['project_version']
limits = {0: 0x8000, 0x8000: 0x9000, 0x10000: 0x810000, 0x810000: 0xb10000, 0xb10000: 0xb12000}
images = {int(addr, 16): build / name for addr, name in args['flash_files'].items()}
if project['target'] != 'esp32s3' or images.keys() != limits.keys():
    raise ValueError('Unexpected board or partition layout')
parts = []
checksums = []
site.mkdir(parents=True, exist_ok=True)
for offset, limit in limits.items():
    image = images[offset]
    data = image.read_bytes()
    if not data or offset + len(data) > limit:
        raise ValueError(f'Invalid length: {image.name}')
    (site / image.name).write_bytes(data)
    parts.append({'path': image.name, 'offset': offset})
    checksums.append(f'{hashlib.sha256(data).hexdigest()}  {image.name}')
manifest = {'name': 'XiaoQi 1.75C', 'version': version, 'new_install_prompt_erase': True,
            'builds': [{'chipFamily': 'ESP32-S3', 'parts': parts}]}
(site / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n', encoding='utf8')
(site / 'SHA256SUMS.txt').write_text('\n'.join(checksums) + '\n', encoding='ascii')
with ZipFile(build / f'XiaoQi-175C-v{version}.zip', 'w', ZIP_DEFLATED) as archive:
    for part in parts:
        archive.write(site / part['path'], part['path'])
    for name in ('manifest.json', 'SHA256SUMS.txt'):
        archive.write(site / name, name)
    for name in ('INSTALL.md', 'LICENSE', 'THIRD_PARTY_NOTICES.md', 'FONT-LICENSE.txt'):
        archive.write(root / name, name)
    for path in sorted((root / 'licenses').glob('*.txt')):
        archive.write(path, 'licenses/' + path.name)
