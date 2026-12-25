"""Reproducible product provenance, plus volatile diagnostics kept out of matching."""
import hashlib
import os
import pathlib
import re
import subprocess
import time

P = pathlib.Path
PRODUCT = ('src', 'include', 'cmake', 'CMakeLists.txt', 'third_party')


def normal(data):
    return data.replace(b'\r\n', b'\n')


def product_bytes(path, data):
    # CRLF normalization applies to text only. Archives are exact build inputs.
    return data if path.suffix == '.gz' else normal(data)


def git(*args):
    return subprocess.check_output(['git', *args])


def product():
    # All tracked paths plus nonignored new product inputs. Never change git config.
    raw = git('status', '--porcelain', '-uall', '--', *PRODUCT).decode()
    paths = set(git('ls-files', '-z', '--cached', '--others', '--exclude-standard',
                    '--', *PRODUCT).decode().split('\0'))
    tracked = set(git('ls-tree', '-rz', '--name-only', 'HEAD', '--', *PRODUCT)
                  .decode().split('\0'))
    tree = hashlib.sha256()
    dirty, eol = [], []
    for path in sorted((paths | tracked) - {''}):
        f = P(path)
        if not f.is_file():
            dirty.append(path)
            continue
        data = f.read_bytes()
        normalized = product_bytes(f, data)
        tree.update(path.encode() + b'\0' + hashlib.sha256(normalized).digest())
        if path not in tracked:
            dirty.append(path)
            continue
        head = git('show', 'HEAD:' + path)
        if product_bytes(f, head) != normalized:
            dirty.append(path)
        elif head != data:
            eol.append(path)
    return dict(dirty=bool(dirty), differences=dirty, line_endings=eol,
                sha256=tree.hexdigest(), git_status=raw)


def read(path):
    try:
        return P(path).read_text().strip()
    except OSError:
        return None


def power():
    try:
        proc = subprocess.run(['powercfg.exe', '/getactivescheme'],
                              capture_output=True, timeout=4)
        match = re.search(r'[\da-fA-F-]{36}', proc.stdout.replace(b'\0', b'').decode(errors='ignore'))
        return match[0] if match else None
    except (OSError, subprocess.TimeoutExpired):
        return None


def environment():
    mem = dict(line.split(':',1) for line in P('/proc/meminfo').read_text().splitlines())
    mhz = [float(s.split(':')[1]) for s in P('/proc/cpuinfo').read_text().splitlines()
           if s.startswith('cpu MHz')]
    return dict(time=time.time(), load=os.getloadavg(), windows_power_plan=power(),
                mem_total_kib=int(mem['MemTotal'].split()[0]),
                available_kib=int(mem['MemAvailable'].split()[0]),
                cpu_mhz_range=[min(mhz), max(mhz)] if mhz else None,
                governor=read('/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor'),
                cpu_max=read('/sys/fs/cgroup/cpu.max'),
                memory_max=read('/sys/fs/cgroup/memory.max'),
                wsl_config_present=P('/etc/wsl.conf').exists())


def snapshot(pid, origin, previous):
    """Parent is TX, its forked child is RX. Sample without another shell."""
    children = read(f'/proc/{pid}/task/{pid}/children')
    if not children:
        return None
    tick = time.monotonic() - origin
    row = dict(second=tick)
    for role, proc in [('TX',pid), ('RX',int(children.split()[0]))]:
        folder = P('/proc') / str(proc)
        try:
            stat = (folder/'stat').read_text().rsplit(')',1)[1].split()
            cpu = (int(stat[11])+int(stat[12])) / os.sysconf('SC_CLK_TCK')
            rss = int(stat[21])*os.sysconf('SC_PAGE_SIZE')//1024
            span = tick - (previous['second'] if previous else 0)
            used = cpu - (previous[role]['cpu_s'] if previous else 0)
            row[role] = dict(pid=proc, cpu_pct=100*used/span, cpu_s=cpu,
                             rss_kib=rss, threads=int(stat[17]),
                             fds=len(list((folder/'fd').iterdir())))
        except (OSError, IndexError):
            return None
    return row
