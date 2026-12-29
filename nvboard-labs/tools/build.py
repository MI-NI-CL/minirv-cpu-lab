"""从 RTL、官方 NVBoard 及约束文件生成仿真器。所有中间文件放在本项目 build 下。"""
import argparse
import hashlib
import concurrent.futures
import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
os.chdir(ROOT)
NV = ROOT / 'vendor/nvboard'
HOST = ROOT/'build/host'
WIN = os.name == 'nt'
VER = os.getenv('VERILATOR', 'verilator')
CXX = os.getenv('CXX', 'g++')
os.environ['NVBOARD_HOME'] = NV.as_posix()
os.environ['PYTHON3'] = Path(sys.executable).as_posix()
if WIN:
    # 只展开项目自带的固定版本归档，绝不修改系统工具链。
    for filename, checksum, dest, target in [
        ('mingw-w64-ucrt-x86_64-verilator-5.054-1-any.pkg.tar.zst',
         '1f2f5b3b7910122e43a9e770b55b1758e6bf597f83d4ad237d075ec7b1661102',
         HOST, 'ucrt64/bin/verilator_bin.exe'),
        ('make-4.4.1-3-x86_64.pkg.tar.zst',
         'af0bdba17f06fe037f0194069adaa31a8fe45f1a11381501896aea1fae37bd5d',
         HOST/'make', 'usr/bin/make.exe')
    ]:
        archive = ROOT/'vendor/toolchain'/filename
        if not (dest/target).is_file() and archive.exists():
            if hashlib.sha256(archive.read_bytes()).hexdigest() != checksum:
                raise RuntimeError('Toolchain checksum failed: '+filename)
            dest.mkdir(exist_ok=True, parents=True)
            subprocess.run(['tar.exe', '-xf', archive, '-C', dest], check=True)
    msys = Path(os.getenv('MSYS2_ROOT', 'C:/msys64'))
    os.environ['PATH'] = os.pathsep.join([str(msys/'ucrt64/bin'), str(msys/'usr/bin'),
                            str(HOST/'make/usr/bin'), os.environ['PATH']])
    if 'VERILATOR' not in os.environ and (HOST/'ucrt64/bin/verilator_bin.exe').exists():
        VER = str(HOST/'ucrt64/bin/verilator_bin.exe')
        os.environ['VERILATOR_ROOT'] = (HOST/'ucrt64/share/verilator').as_posix()
    sdl = [ROOT/'vendor'/name/'x86_64-w64-mingw32' for name in
           ['SDL2-2.30.11', 'SDL2_image-2.8.4', 'SDL2_ttf-2.24.0']]
    includes = ['-I'+(folder/'include/SDL2').as_posix() for folder in sdl]
    libs = [(folder/'lib'/('lib'+name+'.dll.a')).as_posix() for folder, name in
            zip(sdl, ['SDL2','SDL2_image','SDL2_ttf'])][::-1] + ['-static']
else:
    includes = subprocess.check_output(['sdl2-config','--cflags'], text=True).split()
    libs = ['-lSDL2_image', '-lSDL2_ttf', '-lSDL2']

def run(*args):
    subprocess.run(list(map(str, args)), check=True)

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('-j', type=int, default=5)
    parser.add_argument('--lint', action='store_true')
    parser.add_argument('--board-only', action='store_true')
    parser.add_argument('--force', action='store_true')
    opts = parser.parse_args()
    for name in ('bin','build/nv','build/obj','evidence'):
        Path(name).mkdir(exist_ok=True, parents=True)
    rtl = [p.as_posix() for p in sorted(Path('rtl').glob('*.sv'))]
    flags = ['-Wall','-Wno-DECLFILENAME','--top-module','labs_top','--timescale','1ns/1ns']
    run(VER, '--lint-only', *flags, *rtl)
    print('RTL lint OK', flush=True)
    if opts.lint: return
    if WIN:
        for folder in sdl:
            for dll in (folder/'bin').glob('*.dll'):
                shutil.copy2(dll, 'bin')
    run(sys.executable, NV/'scripts/auto_pin_bind.py', 'board/labs.nxdc','build/bind.cpp')
    files = [p for p in sorted((NV/'src').glob('*.cpp'))
             if p.stem not in ('event','keyboard','nvboard','timer')]
    files += [Path('sim/nv_adapter.cpp')]
    headers = list((NV/'include').glob('*.h')) + list((NV/'usr/include').glob('*.h')) + [
        NV/'src'/f for f in ('event.cpp','keyboard.cpp','nvboard.cpp','at_scancode.h')]
    latest = max(p.stat().st_mtime_ns for p in headers + [Path(__file__)])
    def compile_one(src):
        obj = 'build/nv/'+src.stem+'.o'
        if opts.force or not Path(obj).exists() or Path(obj).stat().st_mtime_ns < max(latest,src.stat().st_mtime_ns):
            run(CXX, '-std=gnu++17', '-O2', '-DSDL_MAIN_HANDLED','-Ivendor/nvboard/include',
                '-Ivendor/nvboard/src', *includes, '-c', src, '-o', obj)
        return obj
    with concurrent.futures.ThreadPoolExecutor(max_workers=opts.j) as pool:
        objects = list(pool.map(compile_one, files))
    run('ar', 'rcs', 'build/nvboard.a', *objects)
    print('NVBoard archive OK', flush=True)
    if opts.board_only: return
    app = 'labs.exe' if WIN else 'labs'
    cflags = ['-std=c++17', '-DSDL_MAIN_HANDLED', '-DVL_TIME_CONTEXT',
              '-I'+(NV/'usr/include').as_posix(), *includes]
    ldflags = [(ROOT/'build/nvboard.a').as_posix(), *libs]
    run(VER, *flags, '--cc', '--exe', '--build','--trace-vcd', '--trace-structs',
        '-j',opts.j,'--Mdir','build/obj','-o',app,
        '-CFLAGS',' '.join(cflags),'-LDFLAGS',' '.join(ldflags),
        *rtl,'build/bind.cpp','sim/main.cpp','sim/panel.cpp','sim/check.cpp')
    shutil.copy2(Path('build/obj')/app, 'bin')
    print('Built bin/'+app, flush=True)

if __name__=='__main__':
    main()
