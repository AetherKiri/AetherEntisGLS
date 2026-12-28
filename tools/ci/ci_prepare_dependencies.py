#!/usr/bin/env python3
"""Verify a clean checkout using pinned upstream archives, without game inputs.

Prepare SDL and FreeType outside Git and verify the committed font and license inputs.
"""

# Support direct execution from any working directory.
import sys as _sys
from pathlib import Path as _BootstrapPath
_sys.path.insert(0, str(next(parent / "tools" for parent in _BootstrapPath(__file__).resolve().parents
                             if (parent / "tools" / "_bootstrap.py").is_file())))
from _bootstrap import ROOT


import argparse
import json
from pathlib import Path
import time
import urllib.error

import entis_sdk
import motion_verify_imports
import setup_sdl3
import setup_sdl_fonts


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--offline', action='store_true',
                        help='Require the verification archives to be cached already')
    args = parser.parse_args()
    if setup_sdl_fonts.FONT.is_symlink() or not setup_sdl_fonts.FONT.is_file():
        raise RuntimeError(f'Missing committed build input: {setup_sdl_fonts.FONT}')

    dependencies = json.loads((ROOT / 'vendor/official-entis-dependencies.json').read_text())
    inputs = (
        *((ROOT / "build/downloads" / f"{dep['name']}-{dep['archive_sha256']}.tar.gz",
           dep['archive_url'], dep['archive_sha256']) for dep in dependencies),
        (setup_sdl3.ARCHIVE, setup_sdl3.ARCHIVE_URL, setup_sdl3.ARCHIVE_SHA256),
        (setup_sdl_fonts.ARCHIVE, setup_sdl_fonts.ARCHIVE_URL,
         setup_sdl_fonts.ARCHIVE_SHA256),
        (setup_sdl_fonts.OFL, setup_sdl_fonts.OFL_URL, setup_sdl_fonts.OFL_SHA256),
    )
    for path, url, checksum in inputs:
        if args.offline and not path.is_file():
            raise RuntimeError(f'Missing verification cache: {path}; run without --offline')
        for attempt in range(3):
            try:
                setup_sdl_fonts.download_pinned(path, url, checksum, args.offline)
                break
            except (urllib.error.URLError, TimeoutError) as error:
                if args.offline or attempt == 2:
                    raise
                print(f'Download failed ({error}); retrying {url}', flush=True)
                time.sleep(2 ** attempt)

    setup_sdl3.prepare_sdl3(verify_only=False)
    setup_sdl_fonts.prepare_freetype(verify_only=False)
    # verify_only cannot read a game directory: it fails if the committed font
    # is absent. The argument is used only by the separate initial-copy mode.
    setup_sdl_fonts.prepare_font(game_dir=ROOT, verify_only=True)
    entis_sdk.validate()
    motion_verify_imports.main()

    report = ROOT / 'build/ci/dependencies.json'
    report.parent.mkdir(parents=True, exist_ok=True)
    report.write_text(json.dumps({
        'game_inputs_used': False,
        'verification': 'prepared sources compared with pinned upstream inputs',
        'inputs': [{'file': path.relative_to(ROOT).as_posix(), 'url': url,
                    'sha256': checksum} for path, url, checksum in inputs],
    }, indent=2) + '\n')
    print(f'CI dependencies verified; report: {report}')


if __name__ == '__main__':
    main()
