"""Read-only samples of captured texture bindings matched to local weapon packs.

No process writes, thread suspension, broad memory scan, or cache publication.
"""
import argparse
import ctypes as c
from ctypes import wintypes as w
from pathlib import Path
import re


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('capture', type=Path)
    p.add_argument('--pid', required=True, type=int)
    p.add_argument('--runtime', required=True, type=Path)
    p.add_argument('--asset-dir', required=True, type=Path)
    args = p.parse_args()
    packs = []
    for path in args.asset_dir.glob('*.pak'):
        if any(part in path.stem for part in ('pistol', 'rifle', 'shotgun', 'ak47', 'kalash')) and not path.stem.startswith('anim-'):
            if path.stat().st_size <= 16 * 1024 * 1024:
                packs.append((path.name, path.read_bytes()))
    if len(packs) > 128 or sum(len(data) for _, data in packs) > 128 * 1024 * 1024:
        raise ValueError('asset comparison exceeds bounds')
    k = c.WinDLL('kernel32', use_last_error=True)
    k.OpenProcess.argtypes = [w.DWORD, w.BOOL, w.DWORD]
    k.OpenProcess.restype = w.HANDLE
    k.CloseHandle.argtypes = [w.HANDLE]
    k.QueryFullProcessImageNameW.argtypes = [w.HANDLE, w.DWORD, w.LPWSTR, c.POINTER(w.DWORD)]
    k.ReadProcessMemory.argtypes = [w.HANDLE, c.c_void_p, c.c_void_p, c.c_size_t, c.POINTER(c.c_size_t)]
    handle = k.OpenProcess(0x1010, False, args.pid)  # QUERY_LIMITED_INFORMATION | VM_READ
    if not handle:
        raise c.WinError(c.get_last_error())
    try:
        path = c.create_unicode_buffer(32768)
        length = w.DWORD(len(path))
        if not k.QueryFullProcessImageNameW(handle, 0, path, c.byref(length)) or Path(path.value).resolve() != args.runtime.resolve():
            raise ValueError('PID is not the exact requested runtime')
        textures = {}
        for address, fmt, width, height in re.findall(r'texture (0x[0-9a-f]+) (Bc\w+) (\d+)x(\d+)', args.capture.read_text()):
            width, height = int(width), int(height)
            block_size = 8 if fmt.startswith(('Bc1', 'Bc4')) else 16
            size = ((width + 3) // 4) * ((height + 3) // 4) * block_size
            if 0 < size <= 4 * 1024 * 1024:
                textures[int(address, 16)] = (fmt, width, height, size)
        if len(textures) > 512:
            raise ValueError('too many captured texture addresses')
        print(f'Comparing {len(textures)} bound textures with {len(packs)} local weapon packs')
        readable = 0
        for address, (fmt, width, height, size) in textures.items():
            hits = {}
            for i in range(32):
                offset = ((max(0, size - 32) * i // 31) // 16) * 16
                data = c.create_string_buffer(32)
                used = c.c_size_t()
                if not k.ReadProcessMemory(handle, address + offset, data, 32, c.byref(used)) or used.value != 32:
                    continue
                readable += 1
                # Compare one compressed block, not neighbouring blocks whose
                # order may differ between a pack and a tiled GPU allocation.
                needle = data.raw[:8]
                if len(set(needle)) < 6:
                    continue
                for name, pack in packs:
                    found = pack.find(needle)
                    if found >= 0:
                        hits[name] = hits.get(name, 0) + 1
            if hits:
                print(f'{address:#x} {fmt} {width}x{height}: {hits}')
        print(f'Readable bounded samples: {readable}/{len(textures) * 32}; isolated block hits are leads, not asset identity proof')
    finally:
        k.CloseHandle(handle)


if __name__ == '__main__':
    main()
