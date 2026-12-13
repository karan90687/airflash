"""airflash commands for idf.py. Symlink this file into your ESP-IDF project's root folder (next to CMakeLists.txt):
    ln -s <airflash component>/tool/idf_ext.py idf_ext.py      (Windows: copy it, and copy again after updates)


    idf.py -p <port> airflash-install  once per board, over USB: the updater with your Wi-Fi and a flash layout
                                       made for this app, then the app over Wi-Fi as below
    idf.py airflash-flash            build, check, hand over and upload over Wi-Fi
    idf.py airflash-monitor          idf.py monitor over Wi-Fi (crash decoding)
    idf.py airflash-logs             plain log stream
    idf.py airflash-coredump         download + decode the last crash dump
    idf.py airflash-info             what's running on the board
    idf.py airflash-run              updater: boot the installed app again
    idf.py airflash-find             list the airflash boards on this network (--airflash-subnet for bigger ones)

Board address: --airflash-host <ip> or AIRFLASH_HOST; else the board remembered in build/airflash.json (never
swapped for another board silently); else (nothing remembered yet) the only board on the network.
Pairing token: --airflash-token or AIRFLASH_TOKEN; else menuconfig → airflash → Pairing token; else ~/.airflash/token
(created by the first USB install from this laptop).
(ESP-IDF 5.x only loads idf.py extensions from the project folder; a copy goes stale when the component updates.)
"""
import importlib.util
import json
import os
import sys


def _airflash_tool(build_dir):
    """Load airflash.py from the airflash component used by this project's last build."""
    try:
        with open(os.path.join(build_dir, 'project_description.json')) as f:
            components = json.load(f)['build_component_info']
    except (OSError, KeyError, ValueError):
        raise SystemExit('airflash: build the project once first (idf.py build)')
    for name, info in components.items():
        if name == 'airflash' or name.endswith('__airflash'):
            spec = importlib.util.spec_from_file_location('airflash_tool', os.path.join(info['dir'], 'tool', 'airflash.py'))
            tool = importlib.util.module_from_spec(spec)
            spec.loader.exec_module(tool)
            return tool
    raise SystemExit('airflash: the airflash component is not part of this project')


def port_given(argv):
    """-p/--port typed on the command line? (idf.py also fills args.port from ESPPORT.)"""
    return any(a in ('-p', '--port') or a.startswith('--port=') or (a.startswith('-p') and not a.startswith('--'))
               for a in argv)


def action_extensions(base_actions, project_path):
    def command(name, extra=()):
        def callback(action, ctx, args, airflash_host, airflash_token, **kwargs):
            argv = [name, args.project_dir, '--build-dir', args.build_dir] + list(extra)  # -B, else <project>/build
            if name == 'install':  # USB: the port from -p or ESPPORT, the app is built (depends on all)
                if not args.port:
                    raise SystemExit('airflash: the USB install needs the board\'s port: idf.py -p <port> airflash-install')
                argv = ['install', args.project_dir, '--build-dir', args.build_dir, '--port', args.port]
            elif name == 'flash' and port_given(sys.argv[1:]):
                print('note: airflash-flash goes over Wi-Fi and ignores -p; the USB install is '
                      'idf.py -p <port> airflash-install')
            if airflash_host:  # empty: let airflash.py use the remembered board or scan
                argv += ['--host', airflash_host]
            if airflash_token:  # empty: let airflash.py use menuconfig's, else ~/.airflash/token
                argv += ['--token', airflash_token]
            if kwargs.get('airflash_subnet'):
                argv += ['--subnet', kwargs['airflash_subnet']]
            if kwargs.get('airflash_force'):
                argv.append('--force')
            code = _airflash_tool(args.build_dir).main(argv)
            if code:
                raise SystemExit(code)
        return callback

    common = [
        {'names': ['--airflash-host'], 'help': 'Board IP or name.', 'envvar': 'AIRFLASH_HOST', 'default': ''},
        {'names': ['--airflash-token'], 'help': 'pairing token (default: ~/.airflash/token)',
         'envvar': 'AIRFLASH_TOKEN', 'default': ''},
    ]
    return {
        'actions': {
            'airflash-flash': {
                'callback': command('flash', ['--no-build']),  # idf.py builds first (dependency below)
                'help': 'Flash the app over Wi-Fi via the airflash updater.',
                'dependencies': ['all'],
                'options': common + [{'names': ['--airflash-force'], 'is_flag': True,
                                      'help': 'Flash even if the compatibility checks fail.'}],
            },
            'airflash-install': {
                'callback': command('install'),
                'help': 'Once per board, over USB (-p <port>): install the airflash updater with your Wi-Fi, the '
                        'pairing token and a flash layout made for this app, then flash the app over Wi-Fi.',
                'dependencies': ['all'],
                'options': common,
            },
            'airflash-monitor': {'callback': command('monitor'), 'help': 'idf.py monitor over Wi-Fi.', 'options': common},
            'airflash-logs': {'callback': command('logs'), 'help': 'Plain log stream over Wi-Fi.', 'options': common},
            'airflash-coredump': {'callback': command('coredump'), 'help': 'Download and decode the last crash dump.', 'options': common},
            'airflash-info': {'callback': command('info'), 'help': "What's running on the board.", 'options': common},
            'airflash-run': {'callback': command('run'), 'help': 'Updater: boot the installed app.', 'options': common},
            'airflash-find': {'callback': command('find'), 'help': 'List the airflash boards on this network.',
                              'options': common + [{'names': ['--airflash-subnet'], 'default': '',
                                                    'help': "Network to scan (default: this laptop's /24)."}]},
        }
    }
