test_inc = include_directories('../src')

test('timing',
  executable('test_timing',
    files('test_timing.c', '../src/timing.c'),
    include_directories : test_inc))

test('ipc_client',
  executable('test_ipc_client',
    files('test_ipc_client.c', '../src/ipc.c', '../src/timing.c'),
    include_directories : test_inc,
    dependencies        : deps + [dependency('ecore-con', version : efl_version)],
    c_args              : ['-DPREVUE_DATADIR="."']),
  timeout : 30)
