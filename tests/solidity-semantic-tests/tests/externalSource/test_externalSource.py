"""Tests for the externalSource category."""



def test_multiple_equals_signs(harness):
    app = harness.compile_and_deploy("externalSource/contracts/multiple_equals_signs.sol")
    # constructor-only test — deployment succeeding is the assertion

def test_multiple_external_source(harness):
    app = harness.compile_and_deploy("externalSource/contracts/multiple_external_source.sol")
    # constructor-only test — deployment succeeding is the assertion

def test_multisource(harness):
    app = harness.compile_and_deploy("externalSource/contracts/multisource.sol")
    # constructor-only test — deployment succeeding is the assertion

def test_non_normalized_paths(harness):
    app = harness.compile_and_deploy("externalSource/contracts/non_normalized_paths.sol")
    # constructor-only test — deployment succeeding is the assertion

def test_relative_imports(harness):
    app = harness.compile_and_deploy("externalSource/contracts/relative_imports.sol")
    # constructor-only test — deployment succeeding is the assertion

def test_source(harness):
    app = harness.compile_and_deploy("externalSource/contracts/source.sol")
    # constructor-only test — deployment succeeding is the assertion

def test_source_import(harness):
    app = harness.compile_and_deploy("externalSource/contracts/source_import.sol")
    # constructor-only test — deployment succeeding is the assertion

def test_source_import_subdir(harness):
    app = harness.compile_and_deploy("externalSource/contracts/source_import_subdir.sol")
    # constructor-only test — deployment succeeding is the assertion

def test_source_name_starting_with_dots(harness):
    app = harness.compile_and_deploy("externalSource/contracts/source_name_starting_with_dots.sol")
    # constructor-only test — deployment succeeding is the assertion

def test_source_remapping(harness):
    app = harness.compile_and_deploy('externalSource/contracts/source_remapping.sol')
