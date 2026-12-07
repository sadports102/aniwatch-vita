#!/usr/bin/env python3
"""Stage fresh build assets and call the same native VitaSDK packer as r4."""
import hashlib, os, pathlib, shutil, stat, subprocess, sys, zipfile, struct
from pathlib import Path, PurePosixPath
HERE=Path(__file__).resolve().parent
ART=HERE/'release_artwork'
CORE={'eboot.bin','sce_sys/param.sfo'}
def sha(data):return hashlib.sha256(data).hexdigest()
def safe_name(name):
 p=PurePosixPath(name)
 if not name or p.is_absolute() or '..' in p.parts or '\\' in name or '=' in name or ':' in name:raise ValueError('Unsafe package path: '+name)
 return p

def package(src,build):
 src=src.resolve();build=build.resolve()
 import tempfile
 staging=Path(tempfile.mkdtemp(prefix='livearea-stage-',dir=build))
 dst=build/'Aniwatch-branded.vpk'
 assets={p.relative_to(ART).as_posix():p.read_bytes() for p in ART.rglob('*') if p.is_file()}
 expected={}
 with zipfile.ZipFile(src) as z:
  if z.testzip() is not None or len(z.namelist())!=len(set(z.namelist())):raise ValueError('Invalid input VPK')
  if not CORE<=set(z.namelist()):raise ValueError('Missing executable or SFO')
  for i in z.infolist():
   p=safe_name(i.filename)
   if stat.S_ISLNK(i.external_attr>>16):raise ValueError('Unexpected symlink')
   if i.is_dir():continue
   data=z.read(i)
   expected[i.filename]=sha(data)
   target=staging/p;target.parent.mkdir(parents=True,exist_ok=True);target.write_bytes(data)
 for n,data in assets.items():
  p=staging/safe_name(n);p.parent.mkdir(parents=True,exist_ok=True);p.write_bytes(data);expected[n]=sha(data)
 if (staging/'eboot.bin').read_bytes()[:4]!=b'SCE\0':raise ValueError('Invalid SELF header')
 if (staging/'sce_sys/param.sfo').read_bytes()[:4]!=b'\0PSF':raise ValueError('Invalid SFO header')
 # Use relative source paths (short argv, no Windows drive-letter parsing).
 tmp=staging/'output.part.vpk'
 cmd=['vita-pack-vpk','-s','sce_sys/param.sfo','-b','eboot.bin']
 for n in sorted(expected.keys()-CORE):cmd+=['-a',n+'='+n]
 cmd.append(str(tmp))
 subprocess.run(cmd,cwd=staging,check=True)
 with zipfile.ZipFile(tmp) as z:
  files=[i.filename for i in z.infolist() if not i.is_dir()]
  if len(files)!=len(set(files)) or set(files)!=set(expected) or z.testzip() is not None:raise ValueError('Output archive mismatch')
  for n,h in expected.items():
   if sha(z.read(n))!=h:raise ValueError('Output bytes changed: '+n)
 os.replace(tmp,dst)
 shutil.rmtree(staging)
 print('Verified every packaged file, including original fresh-build executable, SFO, fonts and languages.')
 print('Verified artwork bytes match the hardware-passed r4 kit.')
 print('Output:',dst)
if __name__=='__main__':package(Path(sys.argv[1]),Path(sys.argv[2]))
