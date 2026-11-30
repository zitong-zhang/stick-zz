#!/opt/anaconda3/bin/python3
# 把 arduino-cli 要下的东西提前下到它的暂存目录。校验通过后 arduino-cli 就直接用，不再自己下载。
# arduino-cli 下载时不走代理，从 GitHub 直连只有几十 KB/s。esp32 支持包可以走乐鑫镜像（直连，20MB/s），
# Arduino 的库则用 curl 按环境变量里的代理下。
# 支持包的每个依赖都要在这里预取：Arduino 官方总索引里也有一份 esp32 包，arduino-cli 会把两份合并，
# 官方那份里也有的小工具（gdb、esptool、mkspiffs 等）就会用回 GitHub 地址。
# 用法: /opt/anaconda3/bin/python3 tools/prefetch_arduino.py [esp32 平台版本，默认最新]
import concurrent.futures
import hashlib
import json
import os
import re
import subprocess
import sys
import time
import urllib.request
from urllib.parse import urlparse

HERE = os.path.dirname(os.path.abspath(__file__))                       # firmware/tools
REPO = os.path.dirname(os.path.dirname(HERE))                           # 仓库根
OFFICIAL_INDEX = "https://espressif.github.io/arduino-esp32/package_esp32_index.json"
MIRROR_PREFIX = "https://dl.espressif.cn/github_assets/"
MIRROR_INDEX = os.path.join(REPO, "tools", "package_esp32_index_mirror.json")
DATA_DIR = os.environ.get("ARDUINO_DIRECTORIES_DATA", os.path.expanduser("~/Library/Arduino15"))
PACKAGES = os.path.join(DATA_DIR, "staging", "packages")
LIBRARIES = os.path.join(DATA_DIR, "staging", "libraries")
LIBS = ["M5Unified", "NimBLE-Arduino", "ArduinoJson"]                    # 和 lib install 那条命令保持一致
HOSTS = ("arm64-apple-darwin", "aarch64-apple-darwin", "x86_64-apple-darwin", "i386-apple-darwin", "universal-apple-darwin")
WORKERS = 6                                 # 本机是 arm64 Mac；HOSTS 排在前两位的是原生包，后面的靠 Rosetta 跑
TRIES = 8                                   # 一个包最多这样断断续续下几轮


def load_index():
    """镜像索引不在就按规则生成：官方索引原样，只把 GitHub 的下载地址换到乐鑫镜像"""
    if not os.path.exists(MIRROR_INDEX):
        text = urllib.request.urlopen(OFFICIAL_INDEX, timeout=60).read().decode("utf-8")
        os.makedirs(os.path.dirname(MIRROR_INDEX), exist_ok=True)
        with open(MIRROR_INDEX, "w", encoding="utf-8") as f:
            f.write(text.replace("https://github.com/", MIRROR_PREFIX))
    with open(MIRROR_INDEX, encoding="utf-8") as f:
        return json.load(f)


def entry(item):
    """索引里的一个条目转成 (下载地址, 文件名, SHA-256, 字节数)"""
    name = item.get("archiveFileName") or os.path.basename(urlparse(item["url"]).path)
    return item["url"], name, item["checksum"].split(":", 1)[1], int(item.get("size") or 0)


def pick(systems):
    """挑一个本机能用的包：名字完全对上的优先，再退到只差系统版本后缀的（如 i386-apple-darwin11）"""
    for exact in (True, False):
        for host in HOSTS:
            found = next((s for s in systems if s["host"] == host or (not exact and s["host"].startswith(host))), None)
            if found:
                return found
    return None


def core_items(version):
    """esp32 支持包和它的每个工具依赖，各取一个适合本机的包"""
    esp32 = load_index()["packages"][0]
    with open(os.path.join(DATA_DIR, "package_index.json"), encoding="utf-8") as f:
        official = {p["name"]: p["tools"] for p in json.load(f)["packages"]}
    platform = next((p for p in esp32["platforms"] if p["version"] == version), None)
    if platform is None:
        sys.exit(f"索引里没有 esp32 {version}")
    found = [platform]
    for dep in platform["toolsDependencies"]:
        tools = esp32["tools"] if dep["packager"] == esp32["name"] else official.get(dep["packager"], [])
        tool = next((t for t in tools if t["name"] == dep["name"] and t["version"] == dep["version"]), None)
        system = pick(tool["systems"]) if tool else None
        if system is None:
            sys.exit(f"索引里找不到 {dep['packager']}:{dep['name']}@{dep['version']} 适合本机的包")
        found.append(system)
    return [entry(s) for s in found]


def version_key(version):
    """版本串拆成可比较的段，数字段按数值比"""
    return [(0, int(s), "") if s.isdigit() else (1, 0, s) for s in re.split(r"[._\-+]", version)]


def satisfies(version, rule):
    """库索引里的依赖约束，常见的只有 >=x.y.z 和 ^n 两种"""
    rule = (rule or "").strip()
    if rule.startswith(">="):
        return version_key(version) >= version_key(rule[2:].strip())
    if rule.startswith("^"):
        return version.split(".")[0] == rule[1:].strip()
    return True                                          # 空约束、*，或别的写法：认不准就当它满足


def library_items(names):
    """每个库取满足约束的最新版本，连同它的依赖"""
    with open(os.path.join(DATA_DIR, "library_index.json"), encoding="utf-8") as f:
        by_name = {}
        for lib in json.load(f)["libraries"]:
            by_name.setdefault(lib["name"], []).append(lib)
    items, done = [], set()
    queue = [(name, "") for name in names]
    while queue:
        name, rule = queue.pop(0)
        usable = [lib for lib in by_name.get(name, []) if satisfies(lib["version"], rule)]
        if not usable:
            sys.exit(f"库索引里没有 {name} {rule}")
        lib = max(usable, key=lambda lib: version_key(lib["version"]))
        if (lib["name"], lib["version"]) in done:
            continue
        done.add((lib["name"], lib["version"]))
        items.append(lib)
        queue += [(dep["name"], dep.get("version", "")) for dep in lib.get("dependencies") or []]
    return [entry(lib) for lib in items]


def sha256_of(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def fetch(staging, item):
    """下到暂存目录；已经下好且校验对的直接跳过。返回 (文件名, 状态, 字节数)"""
    url, name, want, size = item
    final = os.path.join(staging, name)
    if os.path.exists(final) and sha256_of(final) == want:
        return name, "已有", os.path.getsize(final)
    part = final + ".part"
    cmd = ["curl", "-fsSL", "-C", "-", "-o", part, url, "--retry", "3", "--retry-all-errors", "--retry-delay", "2"]
    if url.startswith(MIRROR_PREFIX):
        cmd += ["--noproxy", "*"]            # 镜像在国内，直连最快；别的地址照常按环境变量走代理
    else:
        cmd += ["--http1.1"]                 # 经代理时 HTTP/2 的流常被掐断
    for attempt in range(1, TRIES + 1):
        if not (size and os.path.exists(part) and os.path.getsize(part) >= size):
            try:
                subprocess.run(cmd, check=True)
            except subprocess.CalledProcessError:
                got = os.path.getsize(part) / 1e6 if os.path.exists(part) else 0
                print(f"    {name} 第 {attempt} 次没下完（{got:.1f}MB），从断点接着下", flush=True)
                continue
        if sha256_of(part) == want:
            os.replace(part, final)
            return name, "已下载", os.path.getsize(final)
        os.remove(part)                      # 下满了却对不上：文件坏了，删掉重来
        print(f"    {name} 校验不对，重新下载", flush=True)
    raise RuntimeError(f"重试 {TRIES} 次仍没下好")


def run(title, staging, items):
    """把一组条目下到暂存目录，返回失败的个数"""
    os.makedirs(staging, exist_ok=True)
    print(f"{title}：{len(items)} 个包", flush=True)
    failed = 0
    with concurrent.futures.ThreadPoolExecutor(max_workers=WORKERS) as pool:
        for item, future in zip(items, [pool.submit(fetch, staging, item) for item in items]):
            try:
                name, state, size = future.result()
                print(f"  {state}  {name}（{size / 1e6:.1f}MB）", flush=True)
            except Exception as e:
                failed += 1
                print(f"  失败  {item[1]}：{e}", flush=True)
    print(f"{title}：{len(items) - failed} 个就绪，{failed} 个失败", flush=True)
    return failed


def main():
    started = time.time()
    version = sys.argv[1] if len(sys.argv) > 1 else load_index()["packages"][0]["platforms"][0]["version"]
    failed = run(f"esp32 {version} 支持包", PACKAGES, core_items(version))
    failed += run("库", LIBRARIES, library_items(LIBS))
    print(f"用时 {time.time() - started:.0f} 秒", flush=True)
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
