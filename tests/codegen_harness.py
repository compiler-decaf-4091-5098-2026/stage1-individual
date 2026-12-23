"""Test harness for stage 3: compile Decaf -> asm -> run in Docker.

The generated assembly targets Linux x86-64 (System V ABI), so the
assemble/link/run cycle runs in a gcc container. Programs are generated on
the host (python), then one `docker run` batch-compiles and executes every
case and prints a machine-readable report.
"""

import os
import subprocess
import tempfile

IMAGE = 'gcc:bookworm'
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REPO = subprocess.run(['git', 'rev-parse', '--show-toplevel'],
                      capture_output=True, text=True, cwd=ROOT).stdout.strip()


def docker_available():
    try:
        r = subprocess.run(['docker', 'info'], capture_output=True,
                           timeout=15)
        return r.returncode == 0
    except (OSError, subprocess.TimeoutExpired):
        return False


def image_present():
    r = subprocess.run(['docker', 'images', '-q', IMAGE],
                       capture_output=True, text=True)
    return bool(r.stdout.strip())


def _workdir():
    # mount a real directory (Windows docker cannot mount the temp root)
    base = os.path.join(tempfile.gettempdir(), 'decaf_codegen_tests')
    os.makedirs(base, exist_ok=True)
    return base


def run_batch(cases, opt_args=()):
    """cases: list of (name, decaf_source, expected_stdout, expected_rc).

    Compiles each source on the host, then assembles, links and runs
    everything inside one container. Returns list of dicts with keys
    name, ok, info. Values expected_stdout are exact (excluding trailing
    newline handling: the program's raw stdout is compared verbatim).
    opt_args: extra compiler flags for every case, e.g. ('-O', 'all').
    """
    work = _workdir()
    if not image_present():
        subprocess.run(['docker', 'pull', '-q', IMAGE], check=False,
                       capture_output=True, timeout=600)
    script = []
    for name, src, _, _ in cases:
        path = os.path.join(work, name + '.decaf')
        with open(path, 'w', encoding='utf-8', newline='\n') as f:
            f.write(src)
        cmd = [sys_executable(), 'decaf.py', '-t', 'assembly', path,
               '-o', os.path.join(work, name + '.s')] + list(opt_args)
        out = subprocess.run(cmd, capture_output=True, text=True, cwd=REPO)
        if out.returncode != 0:
            return [{'name': name, 'ok': False,
                     'info': 'compile failed: ' + out.stderr.strip()}]
        script.append(
            f'gcc -o /work/{name} /work/{name}.s 2>/work/{name}.gccerr && '
            f'/work/{name} > /work/{name}.out 2>/work/{name}.runerr; '
            f'echo "{name} rc=$?"')
    bash = 'set +e\n' + '\n'.join(script) + '\n'
    spath = os.path.join(work, '_run.sh')
    with open(spath, 'w', encoding='utf-8', newline='\n') as f:
        f.write(bash)
    r = subprocess.run(
        ['docker', 'run', '--rm', '-v', f'{work}:/work', '-w', '/work',
         IMAGE, 'bash', '/work/_run.sh'],
        capture_output=True, text=True, timeout=600)
    if r.returncode != 0:
        return [{'name': case[0], 'ok': False,
                 'info': 'docker failed: ' + (r.stderr or r.stdout)[:500]}
                for case in cases]
    rcs = {}
    for line in r.stdout.splitlines():
        if ' rc=' in line:
            n, rc = line.rsplit(' rc=', 1)
            rcs[n] = int(rc)
    results = []
    for name, _, expected_out, expected_rc in cases:
        opath = os.path.join(work, name + '.out')
        got = open(opath, encoding='utf-8', errors='replace').read() \
            if os.path.exists(opath) else None
        rc = rcs.get(name)
        if rc is None:
            results.append({'name': name, 'ok': False,
                            'info': 'no run record (build failure?): see '
                                    + name + '.gccerr'})
        elif got != expected_out:
            results.append({'name': name, 'ok': False,
                            'info': f'output mismatch: {got!r} != '
                                    f'{expected_out!r}'})
        elif rc != expected_rc:
            results.append({'name': name, 'ok': False,
                            'info': f'exit code {rc} != {expected_rc}'})
        else:
            results.append({'name': name, 'ok': True, 'info': ''})
    return results


def sys_executable():
    import sys
    return sys.executable
