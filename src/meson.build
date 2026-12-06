version_h = vcs_tag(
  input    : 'prevue_version.h.in',
  output   : 'prevue_version.h',
  # "git describe" minus the leading "v", so git builds print 0.1.4 /
  # 0.1.4-3-gabc1234, matching the tarball fallback. A failing git (no .git
  # directory) must fail the whole command so the fallback is used.
  command  : ['sh', '-c', 'd=$(git describe) && echo "${d#v}"'],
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
