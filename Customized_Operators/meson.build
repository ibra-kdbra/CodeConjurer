project('opword', 'cpp',
  version: '1.0.0',
  meson_version: '>=1.1',
  default_options: ['cpp_std=c++17', 'warning_level=2', 'buildtype=release'])

opword_dep = declare_dependency(include_directories: include_directories('include'), version: meson.project_version())
meson.override_dependency('opword', opword_dep)

opword_headers = [
  'arithmetic.hpp',
  'choice.hpp',
  'comparison.hpp',
  'core.hpp',
  'literals.hpp',
  'membership.hpp',
  'opword.hpp',
  'tolerance.hpp',
  'version.hpp',
]
opword_detail_headers = [
  'floating.hpp',
  'operand.hpp',
  'range.hpp',
  'values.hpp',
]
foreach header : opword_headers
  install_headers('include/opword' / header, subdir: 'opword')
endforeach
foreach header : opword_detail_headers
  install_headers('include/opword/detail' / header, subdir: 'opword/detail')
endforeach

import('pkgconfig').generate(
  name: 'opword',
  description: 'Words as infix operators for C++17',
  version: meson.project_version(),
  install_dir: get_option('datadir') / 'pkgconfig',
)

if get_option('demo') and not meson.is_subproject()
  demo = executable('opword-demo', 'demo/demo.cpp', dependencies: opword_dep, install: true)
endif

if get_option('tests') and not meson.is_subproject()
  subdir('tests')
endif
