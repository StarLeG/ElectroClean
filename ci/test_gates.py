# SPDX-License-Identifier: GPL-3.0-or-later
"""Отрицательные и граничные примеры для блокирующих проверок CI."""

import hashlib
import tempfile
import unittest
from pathlib import Path

from gates import (check_coverage, check_grype, check_sarif, check_inventory,
                   read_cobertura, read_lcov, verify_digest)


class GatesTest(unittest.TestCase):
    def test_exact_limits(self):
        def records(covered, count):
            return {i + 1: i < covered for i in range(count)}

        for covered, core, valid in [(8500, 9000, True), (8499, 9000, False),
                                     (9000, 8999, False)]:
            files = {'core/a.cpp': records(core, 10000),
                     'ui/b.cpp': records(2 * covered - core, 10000)}
            with self.subTest(covered=covered, core=core):
                if valid:
                    check_coverage(files, set(files))
                else:
                    with self.assertRaises(ValueError):
                        check_coverage(files, set(files))

    def test_missing_and_empty_files(self):
        for files in [{}, {'core/a.cpp': {}}, {'ui/b.cpp': {1: True}},
                      {'core/a.cpp': {1: True}}]:
            with self.assertRaises(ValueError):
                check_coverage(files, {'core/a.cpp', 'ui/b.cpp'})

    def test_formats_merge_duplicate_lines(self):
        expected = {'core/a.cpp': {3: True, 4: False}}
        self.assertEqual(read_lcov('SF:src/core/a.cpp\nDA:3,0\nDA:3,1\nDA:4,0\nend_of_record\n'), expected)
        xml = r'<coverage><class filename="src\core\a.cpp"><lines><line number="3" hits="1"/><line number="3" hits="0"/><line number="4" hits="0"/></lines></class></coverage>'
        self.assertEqual(read_cobertura(xml), expected)
        with self.assertRaises(ValueError):
            read_lcov('SF:src/core/a.cpp\nDA:3,1\n')

    def test_codeql_severity(self):
        for severity in ['6.9', '7.0', '9.8', 'NaN', 'unknown']:
            rule = {'id': 'example', 'properties': {'security-severity': severity}}
            run = {'tool': {'driver': {'name': 'CodeQL'}, 'extensions': [{'rules': [rule]}]},
                   'results': [{'ruleId': 'example'}]}
            if severity == '6.9':
                check_sarif({'runs': [run]})
            else:
                with self.assertRaises(ValueError):
                    check_sarif({'runs': [run]})

    def test_scan_failure(self):
        for report in [{}, {'runs': []}, {'runs': [{'tool': {'driver': {'name': 'CodeQL'}},
                                                   'results': [], 'invocations': [{'executionSuccessful': False}]}]}]:
            with self.assertRaises(ValueError):
                check_sarif(report)
        for report in [{}, {'components': []}, {'components': [{'name': 'qt'}]}]:
            with self.assertRaises(ValueError):
                check_inventory(report, {'qt', 'icu'})
        check_inventory({'components': [{'name': 'qt', 'version': '6.12.0'},
                                        {'name': 'icu', 'version': '73.2'}]}, {'qt', 'icu'})
        for severity in ['High', 'Critical', 'Medium', 'Low']:
            report = {'matches': [{'vulnerability': {'severity': severity, 'id': 'TEST'}}]}
            if severity in ['High', 'Critical']:
                with self.assertRaises(ValueError):
                    check_grype(report)
            else:
                check_grype(report)
        with self.assertRaises(ValueError):
            check_grype({})

    def test_modified_archive(self):
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / 'archive'
            path.write_bytes(b'original')
            digest = hashlib.sha256(path.read_bytes()).hexdigest()
            verify_digest(path, digest)
            path.write_bytes(b'changed')
            with self.assertRaises(ValueError):
                verify_digest(path, digest)
