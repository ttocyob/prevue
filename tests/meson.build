test_inc   = include_directories('../src')
test_cargs = ['-DPREVUE_DATADIR="' + meson.project_build_root() / 'data' / 'minimap' + '"']
test_png   = meson.project_source_root() / 'data' / 'icons' / 'prevue-128.png'

test('timing',
  executable('test_timing',
    files('test_timing.c', '../src/timing.c'),
    include_directories : test_inc))

test('ipc_client',
  executable('test_ipc_client',
    files('test_ipc_client.c', '../src/ipc.c', '../src/timing.c'),
    include_directories : test_inc,
    dependencies        : deps,
    c_args              : test_cargs),
  timeout : 30)

image_srcs = files('../src/image.c', '../src/minimap.c', '../src/timing.c')

test('image',
  executable('test_image',
    files('test_image.c') + image_srcs,
    include_directories : test_inc,
    dependencies        : deps,
    c_args              : test_cargs),
  args    : [procvue_edj],
  depends : procvue_edj)

# needs a display; reports SKIP (77) without one
test('image_ui',
  executable('test_image_ui',
    files('test_image_ui.c') + image_srcs,
    include_directories : test_inc,
    dependencies        : deps,
    c_args              : test_cargs),
  args    : [test_png, procvue_edj],
  depends : procvue_edj,
  timeout : 30)
