# SPDX-License-Identifier: GPL-3.0-or-later
"""Дополняет CycloneDX библиотеками и сборочными инструментами без манифеста."""

import json
import os
import re
import subprocess
import sys
from pathlib import Path


def supplement(bom, name, version, purl, cpe=None):
    if not version:
        raise ValueError(f'No version for {name}')
    component = {'name': name, 'version': version, 'type': 'library', 'purl': purl,
                 'bom-ref': purl}
    if cpe:
        component['cpe'] = cpe
    packages = bom.setdefault('components', [])
    for existing in packages:
        if existing.get('purl') == purl:
            if cpe:
                existing['cpe'] = cpe
            return
    packages.append(component)


def main():
    path = Path(sys.argv[1])
    bom = json.loads(path.read_text(encoding='utf-8'))
    if bom.get('bomFormat') != 'CycloneDX':
        raise ValueError('Syft: expected CycloneDX')
    qt = Path(os.environ['QT_ROOT_DIR'])
    qt_version = subprocess.check_output([qt / 'bin/qmake', '-query', 'QT_VERSION'],
                                         text=True).strip()
    if not re.fullmatch(r'\d+\.\d+\.\d+', qt_version):
        raise ValueError('Invalid Qt version')
    supplement(bom, 'qt', qt_version, f'pkg:generic/qt@{qt_version}',
               f'cpe:2.3:a:qt:qt:{qt_version}:*:*:*:*:*:*:*')
    windows = Path('inventory/windows')
    win_version = (windows / 'qt-version.txt').read_text(encoding='utf-8-sig').strip()
    if not re.fullmatch(r'\d+\.\d+\.\d+', win_version):
        raise ValueError('Windows Qt version missing')
    supplement(bom, 'qt', win_version, f'pkg:generic/qt@{win_version}',
               f'cpe:2.3:a:qt:qt:{win_version}:*:*:*:*:*:*:*')
    packages = (windows / 'requirements.txt').read_text(encoding='utf-8-sig').splitlines()
    versions = {name.lower(): version for name, version in (line.split('==', 1) for line in packages)}
    for package in ('aqtinstall', 'py7zr'):
        installed = versions[package]
        supplement(bom, package, installed, f'pkg:pypi/{package}@{installed}')
    for binary in ('cmake', 'ninja'):
        output = subprocess.check_output([binary, '--version'], text=True).splitlines()[0]
        installed = output.split()[-1]
        supplement(bom, binary, installed, f'pkg:generic/{binary}@{installed}')
    path.write_text(json.dumps(bom, indent=2) + '\n', encoding='utf-8')
    print('CycloneDX:', len(bom['components']), 'components, Qt Linux:', qt_version, 'Windows:', win_version)


if __name__ == '__main__':
    main()
