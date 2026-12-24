project('nekorender', 'c',
  version: '0.1.0',
  license: 'MIT',
  default_options: ['c_std=gnu17', 'warning_level=2', 'buildtype=release'],
  meson_version: '>=0.60.0')

cc = meson.get_compiler('c')
dl_dep = cc.find_library('dl', required: false)
gl_dep = dependency('gl', required: false)
x11_dep = dependency('x11', required: false)

# Debian 13 Trixie / Intel Sandy Bridge (i5-2520M): AVX only, no AVX2/FMA.
add_project_arguments(
  '-march=sandybridge', '-mtune=sandybridge', '-O3',
  language: 'c',
)

if get_option('lto')
  add_project_arguments('-flto', language: 'c')
  add_project_link_arguments('-flto', language: 'c')
endif

pgo = get_option('pgo')
if pgo == 'generate'
  add_project_arguments('-fprofile-generate', language: 'c')
  add_project_link_arguments('-fprofile-generate', language: 'c')
elif pgo == 'use'
  add_project_arguments('-fprofile-use', '-fprofile-correction', language: 'c')
  add_project_link_arguments('-fprofile-use', '-fprofile-correction', language: 'c')
endif

inc = include_directories('include', 'src/shim')

neko_gl45 = shared_library('neko_gl45',
  ['src/shim/shim.c', 'src/shim/glsl.c', 'src/shim/dsa.c'],
  include_directories: inc,
  dependencies: [dl_dep, gl_dep],
  version: meson.project_version(),
  soversion: '0',
  install: true,
  install_dir: get_option('libdir'),
)

if gl_dep.found() and x11_dep.found()
  test_gl45 = executable('test_gl45', 'tests/test_gl45.c',
    dependencies: [gl_dep, x11_dep],
    install: false,
  )
  test('gl45-conformance', test_gl45,
    env: {
      'LD_PRELOAD': neko_gl45.full_path(),
      'DISPLAY': ':0',
    },
    timeout: 60,
  )

  executable('bench_gl', 'tools/bench/bench_gl.c',
    dependencies: [gl_dep, x11_dep],
    install: true,
    install_dir: get_option('libdir') / 'neko',
  )
endif

install_subdir('data/profiles', install_dir: get_option('datadir') / 'neko')
install_data(['include/neko_gl45/neko_gl45.h'],
  install_dir: get_option('includedir') / 'neko_gl45')
install_data(['LICENSE', 'howitwork.md'],
  install_dir: get_option('datadir') / 'doc' / 'nekorender')
install_subdir('docs', install_dir: get_option('datadir') / 'doc' / 'nekorender',
  strip_directory: true)
