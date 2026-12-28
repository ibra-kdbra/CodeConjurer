headers = include_directories('support', '../src/app', '../src/core')

# The library: files in memory, written by the tests themselves.
unit_tests = executable('unit_tests',
  'support/class_file.cpp',
  'support/elf_builder.cpp',
  'support/json_reader.cpp',
  'support/reports.cpp',
  '../src/app/command_line.cpp',
  'unit/archive_test.cpp',
  'unit/byte_view_test.cpp',
  'unit/class_catalog_test.cpp',
  'unit/command_line_test.cpp',
  'unit/comparison_test.cpp',
  'unit/damaged_files_test.cpp',
  'unit/elf_file_test.cpp',
  'unit/json_writer_test.cpp',
  'unit/machine_test.cpp',
  'unit/name_pattern_test.cpp',
  'unit/other_machines_test.cpp',
  'unit/readable_names_test.cpp',
  'unit/symbol_index_test.cpp',
  'unit/symbol_report_test.cpp',
  'unit/text_test.cpp',
  'unit/virtual_tables_test.cpp',
  include_directories: headers,
  link_with: core,
  dependencies: gtest)
test('unit', unit_tests, protocol: 'gtest', timeout: 600)

# The finished program: run with files that the compilers of this machine have made.
if host_machine.system() != 'windows'
  build_samples = executable('build_samples', 'tools/build_samples.cpp')
  tools = []
  foreach names : [['g++'], ['clang++', 'clang++-18'], ['strip'], ['objcopy'], ['ar'], ['ld.lld', 'ld.lld-18']]
    tool = find_program(names, required: false)
    tools += tool.found() ? tool.full_path() : '-'
  endforeach
  samples = custom_target('samples',
    output: 'manifest.txt',
    command: [build_samples, meson.current_source_dir() / 'samples', '@OUTDIR@', tools],
    depend_files: files(
      'samples/fleet.cpp', 'samples/fleet.h', 'samples/folded.cpp', 'samples/letters.cpp', 'samples/modern.cpp', 'samples/offsets.cpp',
      'samples/plugin.cpp', 'samples/plugin_base.cpp', 'samples/plugin_base.h', 'samples/shapes.cpp', 'samples/shapes.h',
      'samples/version_new.cpp', 'samples/version_old.cpp', 'samples/virtuals.cpp'))
  system_tests = executable('system_tests',
    'support/class_file.cpp',
    'support/elf_builder.cpp',
    'support/json_reader.cpp',
    'support/process.cpp',
    'support/samples.cpp',
    'support/tables.cpp',
    'system/damaged_samples_test.cpp',
    'system/kinds_of_files_test.cpp',
    'system/performance_test.cpp',
    'system/program_test.cpp',
    'system/referee_test.cpp',
    'system/requirements_test.cpp',
    include_directories: headers,
    cpp_args: ['-DABIDUMP_PROGRAM="' + program.full_path() + '"', '-DABIDUMP_SAMPLES="' + meson.current_build_dir() + '"'],
    dependencies: gtest)
  test('system', system_tests, protocol: 'gtest', timeout: 600, depends: [program, samples])
endif
