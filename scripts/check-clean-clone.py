#!/usr/bin/env python3
"""Validate the current source in a fresh clone, leaving the source Git state alone."""
import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--jobs', type=int, default=3)
    parser.add_argument('--llvm-prefix', type=Path)
    parser.add_argument('--work-dir', type=Path)
    args = parser.parse_args()
    work = args.work_dir or Path(tempfile.mkdtemp(prefix='vyoma-clean-clone-'))
    work.mkdir(parents=True, exist_ok=True)
    snapshot, clone = work / 'snapshot', work / 'checkout'
    log_path = work / 'validation.log'
    with log_path.open('w') as log:
        def run(command, cwd=ROOT, data=None):
            print('+', ' '.join(map(str, command)), flush=True)
            log.write('+ ' + ' '.join(map(str, command)) + '\n')
            log.flush()
            subprocess.run([str(v) for v in command], cwd=cwd, input=data,
                           stdout=log, stderr=subprocess.STDOUT, check=True)

        # Commit a temporary snapshot, including new source files, then clone it.
        # Neither the index nor commits in the user's repository are changed.
        run(['git', 'clone', '--quiet', '--no-hardlinks', ROOT, snapshot])
        patch = subprocess.check_output(['git', 'diff', '--binary', 'HEAD'], cwd=ROOT)
        if patch:
            run(['git', 'apply', '--binary', '-'], cwd=snapshot, data=patch)
        untracked = subprocess.check_output(['git', 'ls-files', '--others', '--exclude-standard', '-z'], cwd=ROOT)
        for entry in untracked.decode().split('\0'):
            if not entry:
                continue
            dest = snapshot / entry
            dest.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(ROOT / entry, dest, follow_symlinks=False)
        run(['git', 'add', '-A'], cwd=snapshot)
        run(['git', '-c', 'user.name=Vyoma validation', '-c', 'user.email=validation@localhost',
             '-c', 'commit.gpgsign=false', 'commit', '--quiet', '--allow-empty', '-m', 'Clean-clone validation snapshot'], cwd=snapshot)
        run(['git', 'clone', '--quiet', '--no-hardlinks', snapshot, clone])
        assert not subprocess.check_output(['git', 'status', '--porcelain'], cwd=clone)
        run(['git', 'rev-parse', 'HEAD'], cwd=clone)
        run(['cmake', '-S', '.', '-B', 'build', '-DCMAKE_BUILD_TYPE=Release'], cwd=clone)
        run(['cmake', '--build', 'build', '-j', args.jobs], cwd=clone)
        run(['make', 'test'], cwd=clone)
        backend = ['cmake', '-S', '.', '-B', 'build-backend', '-DVYOMA_BUILD_BACKEND=ON', '-DCMAKE_BUILD_TYPE=Release']
        if args.llvm_prefix:
            prefix = args.llvm_prefix.resolve()
            backend += [f'-DLLVM_DIR={prefix}/lib/cmake/llvm', f'-DMLIR_DIR={prefix}/lib/cmake/mlir',
                        f'-DVYOMA_CLANG_EXECUTABLE={prefix}/bin/clang',
                        f'-DVYOMA_MLIR_TRANSLATE_EXECUTABLE={prefix}/bin/mlir-translate']
        run(backend, cwd=clone)
        run(['cmake', '--build', 'build-backend', '-j', args.jobs], cwd=clone)
        run(['ctest', '--test-dir', 'build-backend', '--output-on-failure'], cwd=clone)
        run(['cmake', '--build', 'build-backend', '--target', 'test-backend'], cwd=clone)
        print('PASS: fresh clone, CMake builds, make test, runtime tests and test-backend', file=log)
    print(f'PASS: clean-clone validation; source snapshot and log retained in {work}')


if __name__ == '__main__':
    main()
