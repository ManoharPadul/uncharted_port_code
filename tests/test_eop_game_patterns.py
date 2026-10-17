"""Opt-in, CPU-only EOP matcher check against local dumps; never executes game code."""
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'scripts'))
from prepare import parse_self

GAME_ROOT=os.environ.get('UNCHARTED_TEST_GAME_ROOT')

@unittest.skipUnless(GAME_ROOT,'set UNCHARTED_TEST_GAME_ROOT for local-dump checks')
class GameEopPatterns(unittest.TestCase):
    def test_actual_executable_patterns(self):
        cases=[('CUSA02320','eboot.bin'),('CUSA02320','big2-ps4_Shipping.elf'),
               ('CUSA02320','big3-ps4_Shipping.elf'),('CUSA03280','eboot.bin'),
               ('CUSA03281','eboot.bin'),('CUSA03282','eboot.bin')]
        for title,exe in cases:
            with self.subTest(title=title,exe=exe):
                path=Path(GAME_ROOT)/title/exe
                self.assertTrue(path.is_file(),str(path))
                elf,_,ph,_,_=parse_self(path.read_bytes())
                loads=[p for p in ph if p['type'] in (1,0x61000010)]
                size=max(p['vaddr']+p['memsz'] for p in loads)
                image=bytearray(size)
                for p in loads:
                    image[p['vaddr']:p['vaddr']+p['filesz']]=elf[p['offset']:p['offset']+p['filesz']]
                # Replace ONLY the temporary test image's entry. The source dump is read-only.
                # All guest code is bypassed; execution exits through a synthetic import.
                image[:16]=b'\xff\x25\x02\0\0\0\x90\x90'+b'\0'*8
                content=(struct.pack('<8s5Q',b'BBPROBE1',size,0,1,1,1)+
                         struct.pack('<3Q',0,size,5)+b'eop-test-import'.ljust(128,b'\0')+
                         struct.pack('<QQqq',8,1,0,0)+image)
                with tempfile.TemporaryDirectory() as temp:
                    fixture=Path(temp)/'eop.bin'
                    fixture.write_bytes(content)
                    result=subprocess.run([str(ROOT/'out/uncharted-runtime.exe'),str(fixture),
                                           '--cpu-only'],capture_output=True,text=True,timeout=30)
                self.assertEqual(result.returncode,20,result.stdout+result.stderr)
                self.assertIn('waits for the GPU',result.stdout,result.stdout+result.stderr)
                print(title,exe,next(line for line in result.stdout.splitlines()
                                     if 'EOP tick check at' in line))
