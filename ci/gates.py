# SPDX-License-Identifier: GPL-3.0-or-later
"""Проверки CI. Пустой, повреждённый или неполный отчёт не считается успешным."""

import argparse
import hashlib
import json
import os
import sys
import xml.etree.ElementTree as ET
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]


def verify_digest(path, expected):
    with path.open('rb') as stream:
        if hashlib.file_digest(stream, 'sha256').hexdigest() != expected:
            raise ValueError(f'SHA-256 mismatch: {path.name}')


def source(path):
    """Единый ключ относительно src для отчётов со слешами обоих типов."""
    path = path.replace('\\', '/')
    if path.startswith('src/'):
        return path[4:]
    prefix = (ROOT / 'src').as_posix() + '/'
    if os.path.normcase(path).startswith(os.path.normcase(prefix)):
        return path[len(prefix):]
    return None


def record(files, name, number, hits):
    if not name:
        return
    if int(number) < 1 or int(hits) < 0:
        raise ValueError(f'Invalid line data: {name}')
    lines = files.setdefault(name, {})
    lines[int(number)] = int(hits) > 0 or lines.get(int(number), False)


def read_lcov(text):
    files = {}
    path = None
    for line in text.splitlines():
        if line.startswith('SF:'):
            if path is not None:
                raise ValueError('LCOV: missing end_of_record')
            path = line[3:]
        elif line.startswith('DA:'):
            number, hits, *_ = line[3:].split(',')
            if path is None:
                raise ValueError('LCOV: missing SF')
            record(files, source(path), number, hits)
        elif line == 'end_of_record':
            path = None
    if path is not None:
        raise ValueError('LCOV: truncated file')
    return files


def read_cobertura(text):
    root = ET.fromstring(text)
    files = {}
    roots = [s.text for s in root.findall('./sources/source') if s.text]
    for cls in root.iter('class'):
        path = cls.attrib['filename']
        name = source(path)
        for base in roots:
            if name:
                break
            name = source(base.rstrip('/\\') + '/' + path)
        for line in cls.findall('./lines/line'):
            record(files, name, line.attrib['number'], line.attrib['hits'])
    return files


def check_coverage(files, expected):
    if not expected:
        raise ValueError('No source files in compilation database')
    missing = sorted(name for name in expected if not files.get(name))
    failures = [f'Missing modules: {missing}'] if missing else []
    summary = []
    for name, lines in sorted(files.items()):
        print(f'{name}: {sum(lines.values())}/{len(lines)}')
    for prefix, target in [('', 85), ('core/', 90)]:
        groups = [lines for name, lines in files.items() if name.startswith(prefix)]
        hits = sum(sum(lines.values()) for lines in groups)
        total = sum(len(lines) for lines in groups)
        label = f'src/{prefix}: {hits}/{total} ({100 * hits / max(1, total):.2f}%), minimum {target}%'
        summary.append(label)
        if not total or 100 * hits < target * total:
            failures.append(label)
    print('\n'.join(summary))
    if os.getenv('GITHUB_STEP_SUMMARY') and __name__ == '__main__':
        with open(os.environ['GITHUB_STEP_SUMMARY'], 'a', encoding='utf-8') as output:
            output.writelines(f'- {line}\n' for line in summary)
    if failures:
        raise ValueError('; '.join(failures))


def check_sarif(report):
    if not report.get('runs'):
        raise ValueError('Empty SARIF')
    findings = []
    for run in report['runs']:
        if any(not entry.get('executionSuccessful') for entry in run.get('invocations', [])):
            raise ValueError('CodeQL invocation failed')
        tool = run['tool']
        if tool['driver']['name'] != 'CodeQL' or not isinstance(run.get('results'), list):
            raise ValueError('Missing CodeQL results')
        scores = {}
        for component in [tool['driver'], *tool.get('extensions', [])]:
            for rule in component.get('rules', []):
                properties = rule.get('properties', {})
                raw = properties.get('security-severity')
                if raw is None and 'security' in properties.get('tags', []):
                    continue
                score = float(raw) if raw is not None else 0
                if not 0 <= score <= 10:
                    raise ValueError('Invalid CodeQL severity')
                scores[rule['id']] = max(score, scores.get(rule['id'], 0))
        if not scores:
            raise ValueError('Missing CodeQL rule metadata')
        for result in run['results']:
            rule_id = result.get('ruleId') or result['rule']['id']
            if rule_id not in scores:
                raise ValueError(f'Missing severity for {rule_id}')
            if scores[rule_id] >= 7:
                findings.append(rule_id)
    if findings:
        raise ValueError(f'CodeQL HIGH/CRITICAL: {findings}')


def check_inventory(report, expected):
    packages = {p['name'] for p in report.get('components', []) if p.get('version')}
    if not packages or not expected.issubset(packages):
        raise ValueError(f'Incomplete SBOM: missing {sorted(expected - packages)}')


def check_grype(report):
    if not isinstance(report.get('matches'), list):
        raise ValueError('Missing Grype results')
    blocked = []
    for match in report['matches']:
        finding = match['vulnerability']
        severity = finding['severity'].lower()
        print(finding['id'], severity, match.get('artifact', {}).get('name', ''))
        if severity in ('high', 'critical'):
            blocked.append(finding['id'])
    if blocked:
        raise ValueError(f'Grype HIGH/CRITICAL: {blocked}')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('kind', choices=['coverage', 'sarif', 'grype', 'digest', 'inventory'])
    parser.add_argument('path', type=Path)
    parser.add_argument('arguments', nargs='*')
    args = parser.parse_args()
    if args.kind == 'digest':
        verify_digest(args.path, args.arguments[0])
    elif args.kind == 'coverage':
        commands = json.loads(Path(args.arguments[0]).read_text(encoding='utf-8'))
        expected = {source(cmd['file']) for cmd in commands
                    if cmd['file'].endswith(('.cpp', '.cc', '.cxx')) and source(cmd['file'])}
        read = read_lcov if args.path.suffix == '.info' else read_cobertura
        check_coverage(read(args.path.read_text(encoding='utf-8-sig')), expected)
    elif args.kind == 'sarif':
        paths = list(args.path.rglob('*.sarif'))
        if not paths:
            raise ValueError('No SARIF files')
        for path in paths:
            check_sarif(json.loads(path.read_text(encoding='utf-8-sig')))
    elif args.kind == 'grype':
        check_grype(json.loads(args.path.read_text(encoding='utf-8')))
    else:
        check_inventory(json.loads(args.path.read_text(encoding='utf-8')), set(args.arguments))


if __name__ == '__main__':
    try:
        main()
    except (ValueError, KeyError, OSError, ET.ParseError) as error:
        sys.exit(f'CI: {error}')
