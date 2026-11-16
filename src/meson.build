version_h = vcs_tag(
  input    : 'prevue_version.h.in',
  output   : 'prevue_version.h',
  fallback : meson.project_version(),
)

executable('prevue',
  sources      : files(
    'main.c',
    'image.c',
    'minimap.c',
    'ipc.c',
    'timing.c',
  ) + [version_h],
  dependencies : deps,
  c_args       : ['-DPREVUE_DATADIR="' + (get_option('prefix') / get_option('datadir') / 'prevue') + '"'],
  install      : true,
  install_dir  : get_option('bindir'),
)
