project('abidump', 'cpp',
  version: '1.0.0',
  meson_version: '>= 0.60',
  default_options: ['cpp_std=c++17', 'warning_level=2', 'buildtype=release', 'b_ndebug=if-release'])

# Works on bytes in memory: no files, no terminal.
core = static_library('abidump_core',
  'src/core/archive.cpp',
  'src/core/binary.cpp',
  'src/core/byte_view.cpp',
  'src/core/class_catalog.cpp',
  'src/core/class_report.cpp',
  'src/core/comparison.cpp',
  'src/core/elf_file.cpp',
  'src/core/exports.cpp',
  'src/core/isolated_worker.cpp',
  'src/core/json_writer.cpp',
  'src/core/loaded_image.cpp',
  'src/core/machine.cpp',
  'src/core/name_notes.cpp',
  'src/core/name_pattern.cpp',
  'src/core/readable_names.cpp',
  'src/core/symbol_index.cpp',
  'src/core/symbol_report.cpp',
  'src/core/table_report.cpp',
  'src/core/text.cpp',
  'src/core/virtual_tables.cpp')
core_headers = include_directories('src/core')

link_arguments = []
if host_machine.system() == 'windows' and meson.get_compiler('cpp').get_id() == 'gcc'
  # Long names need some stack while they are translated; the default on Windows is 1 MiB.
  link_arguments += '-Wl,--stack,8388608'
endif
program = executable('abidump',
  'src/app/main.cpp', 'src/app/command_line.cpp', 'src/app/files.cpp',
  link_with: core,
  link_args: link_arguments,
  install: true)

gtest = dependency('gtest', main: true, required: get_option('tests'))
if gtest.found()
  subdir('tests')
endif
