gtest_dep = dependency('gtest', main: true, required: false)
python = import('python').find_installation('python3')

# Every header alone and twice, and all headers in both orders, each in a source file of its own.
header_sources = []
forward = ''
backward = ''
all_headers = []
foreach header : opword_headers
  all_headers += 'opword' / header
endforeach
foreach header : opword_detail_headers
  all_headers += 'opword/detail' / header
endforeach
foreach header : all_headers
  include_line = '#include <' + header + '>\n'
  header_sources += configure_file(
    input: 'header.cpp.in',
    output: header.underscorify() + '.cpp',
    configuration: {'includes': include_line + include_line, 'function': ''},
  )
  forward = forward + include_line
  backward = include_line + backward
endforeach
header_sources += configure_file(
  input: 'header.cpp.in',
  output: 'forward.cpp',
  configuration: {'includes': forward, 'function': 'bool in_first_file(int x) { return x <opword::is> 1 or 2; }'},
)
header_sources += configure_file(
  input: 'header.cpp.in',
  output: 'backward.cpp',
  configuration: {'includes': backward, 'function': 'bool in_second_file(int x) { return x <opword::is> 1 or 2; }'},
)

if gtest_dep.found()
  unit = executable('opword-tests',
    'arithmetic_test.cpp',
    'choice_test.cpp',
    'comparison_test.cpp',
    'global_names_test.cpp',
    'headers_test.cpp',
    'membership_test.cpp',
    'own_words_test.cpp',
    'tolerance_test.cpp',
    'uncommon_types_test.cpp',
    'visible_words_test.cpp',
    header_sources,
    dependencies: [opword_dep, gtest_dep, dependency('threads')])
  test('unit', unit, timeout: 120)
else
  message('GoogleTest was not found, the unit tests are left out')
endif

referee = executable('opword-referee', 'referee.cpp', dependencies: opword_dep)
compiler = meson.get_compiler('cpp').cmd_array()
include_dir = meson.project_source_root() / 'include'
test('referee', python, args: ['-B', files('referee.py'), referee])
test('refused', python, args: ['-B', files('refused.py'), include_dir, compiler, '-std=c++17'], timeout: 120)
if host_machine.system() == 'linux'
  test('machine_code', python, args: ['-B', files('codegen.py'), include_dir, compiler])
endif
if get_option('demo')
  test('demo', python, args: ['-B', files('demo.py'), demo, include_dir])
  test('readme', python, args: ['-B', files('readme.py'), files('../README.md'), include_dir, demo, compiler],
    timeout: 120)
endif
test('install_with_meson', python,
  args: ['-B', files('install.py'), 'meson', meson.project_source_root(), compiler[-1], 'meson'], timeout: 120)
