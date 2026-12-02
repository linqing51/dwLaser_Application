#!/usr/bin/env python3
# -*- coding: utf-8 -*-
# gen_version.py: 构建前读取 Git 信息, 生成 version_generated.h 供固件编译引用。
# 设计要点:
#  1) 仅当生成内容与现有文件不同才写回, 避免每次构建触发全量重编译;
#  2) 日常构建无精确发布 tag 时兜底为 dev 且退出码为 0, 不阻断开发;
#     发布模式(--release 或 FW_RELEASE_BUILD=1)缺少精确 tag 时退出码为 2,
#     阻止未打 tag 的固件被当作正式发布包;
#  3) APP 与 Bootloader 独立发布: app/v<APP版本> / boot/v<主>.<次> 两个 tag 分离;
#  4) 所有输出字符串做 ASCII 清洗, 满足 HMI 显示文本 7 位 ASCII 铁律。

import argparse
import glob
import os
import re
import shutil
import subprocess
import sys
from datetime import datetime

# 发布 tag 前缀与格式: APP 版本可含字母/数字/点/下划线/连字符; Bootloader 只允许一位主/次版本
APP_TAG_PREFIX = "app/v"
BOOT_TAG_PREFIX = "boot/v"
APP_VERSION_RE = re.compile(r"^[0-9A-Za-z._-]+$")
BOOT_TAG_RE = re.compile(r"^boot/v([0-9])\.([0-9])$")
DEFAULT_BOOT_MAJOR = "2"
DEFAULT_BOOT_MINOR = "4"

# 本机 git 安装位置不固化: 先查 PATH/环境变量, 再探测跨平台常见安装目录, 探测不到才走 unknown 兜底
GIT_FALLBACK_GLOBS = [
    r"C:\Program Files\Git\cmd\git.exe",
    r"C:\Program Files (x86)\Git\cmd\git.exe",
    os.path.expanduser(r"~\AppData\Local\Programs\Git\cmd\git.exe"),
    "/usr/bin/git",
    "/usr/local/bin/git",
    "/opt/homebrew/bin/git",
    "/opt/local/bin/git",
    "/snap/bin/git",
]


def find_git():
    # 依次探测: 环境变量 FW_GIT_EXE / PATH / 常见安装目录; 返回可执行文件路径或 None
    configured = os.environ.get("FW_GIT_EXE")
    if configured and os.path.exists(configured):
        return configured
    found = shutil.which("git")
    if found:
        return found
    for candidate in GIT_FALLBACK_GLOBS:
        for hit in glob.glob(candidate):
            if os.path.isfile(hit):
                return hit
    return None


def find_repo_root(start):
    # 从脚本目录逐级向上, 找到含 .git(目录或 worktree 文件)的仓库根
    cur = os.path.abspath(start)
    while True:
        if os.path.exists(os.path.join(cur, ".git")):
            return cur
        parent = os.path.dirname(cur)
        if parent == cur:
            return None
        cur = parent


def run_git(git_exe, root, args):
    if not git_exe:
        return None
    try:
        result = subprocess.run(
            [git_exe] + args,
            cwd=root,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            timeout=10,
        )
        if result.returncode == 0:
            return result.stdout.decode("utf-8", errors="replace").strip()
    except Exception:
        pass
    return None


def ascii_clean(value, fallback="unknown"):
    # 非 ASCII 字节替换为下划线, 保证下发到屏幕的字符串只含 7 位 ASCII
    if not value:
        return fallback
    return value.encode("ascii", errors="replace").decode("ascii").replace("?", "_")


def tags_at_head(git_exe, root, pattern):
    # 返回 HEAD 上匹配 pattern 的全部 tag; 多个 tag 视为歧义, 不进入发布版本
    out = run_git(git_exe, root, ["tag", "--points-at", "HEAD", "--list", pattern])
    if not out:
        return []
    return [line.strip() for line in out.splitlines() if line.strip()]


def nearest_tag(git_exe, root, pattern):
    # 返回从 HEAD 可达的最近 tag; 仅用于 Bootloader 版本兜底, 不作为发布依据
    return run_git(git_exe, root,
                   ["describe", "--tags", "--match", pattern, "--abbrev=0", "HEAD"])


def parse_boot_tag(tag):
    # Bootloader 版本字段只有两个单字符, 只接受 boot/v<一位>.<一位>
    if not tag:
        return None
    match = BOOT_TAG_RE.match(tag)
    if not match:
        return None
    return match.group(1), match.group(2)


def collect(git_exe, root):
    # 构建时刻只取一次: 字符串供诊断/版本显示, 数值供 RTC 掉电初始时间(避免两处取时刻出现秒级偏差)
    build_dt = datetime.now()
    info = {
        "hash": "00000000",
        "branch": "unknown",
        "build_no": 0,
        "dirty": 1,
        "describe": "unknown",
        "build_time": build_dt.strftime("%Y-%m-%d %H:%M:%S"),
        "build_bt": (build_dt.year, build_dt.month, build_dt.day,
                     build_dt.hour, build_dt.minute, build_dt.second),
        "git": 0,
        "app_tag": "none",
        "app_ver": "dev",
        "app_exact": 0,
        "app_reason": "git unavailable",
        "boot_tag": "none",
        "boot_major": DEFAULT_BOOT_MAJOR,
        "boot_minor": DEFAULT_BOOT_MINOR,
        "boot_exact": 0,
        "boot_reason": "git unavailable",
    }
    if not root or not git_exe:
        return info
    info["git"] = 1

    commit = run_git(git_exe, root, ["rev-parse", "--short=8", "HEAD"])
    if commit:
        info["hash"] = ascii_clean(commit)

    branch = run_git(git_exe, root, ["rev-parse", "--abbrev-ref", "HEAD"])
    if branch:
        info["branch"] = "detached" if branch == "HEAD" else ascii_clean(branch)

    count = run_git(git_exe, root, ["rev-list", "--count", "HEAD"])
    if count and count.isdigit():
        info["build_no"] = int(count)

    porcelain = run_git(git_exe, root, ["status", "--porcelain"])
    # 干净工作区输出空串; 命令失败返回 None 时保守判为 dirty
    info["dirty"] = 0 if porcelain == "" else 1

    describe = run_git(git_exe, root, ["describe", "--tags", "--always", "--dirty", "--abbrev=8"])
    if describe:
        info["describe"] = ascii_clean(describe)
    else:
        suffix = "-dirty" if info["dirty"] else ""
        info["describe"] = "g" + info["hash"] + suffix

    # APP 发布版本只认 HEAD 上唯一的 app/v<版本> tag; 无 tag/多 tag/dirty 一律为 dev
    app_tags = tags_at_head(git_exe, root, APP_TAG_PREFIX + "*")
    if len(app_tags) == 0:
        info["app_reason"] = "no " + APP_TAG_PREFIX + "* tag at HEAD"
    elif len(app_tags) > 1:
        info["app_reason"] = "multiple " + APP_TAG_PREFIX + "* tags at HEAD"
    else:
        app_tag = app_tags[0]
        info["app_tag"] = ascii_clean(app_tag)
        app_ver = app_tag[len(APP_TAG_PREFIX):] if app_tag.startswith(APP_TAG_PREFIX) else ""
        if not APP_VERSION_RE.match(app_ver):
            info["app_reason"] = "invalid " + APP_TAG_PREFIX + "* tag"
        elif info["dirty"]:
            info["app_reason"] = "working tree dirty"
        else:
            info["app_ver"] = ascii_clean(app_ver)
            info["app_exact"] = 1
            info["app_reason"] = ""

    # Bootloader 发布版本: HEAD 精确 boot/v<主>.<次> 优先; 否则用最近 boot tag 兜底
    boot_tags = tags_at_head(git_exe, root, BOOT_TAG_PREFIX + "*")
    if len(boot_tags) > 1:
        info["boot_reason"] = "multiple " + BOOT_TAG_PREFIX + "* tags at HEAD"
    elif len(boot_tags) == 1:
        boot_tag = boot_tags[0]
        info["boot_tag"] = ascii_clean(boot_tag)
        parsed = parse_boot_tag(boot_tag)
        if parsed is None:
            info["boot_reason"] = "invalid " + BOOT_TAG_PREFIX + "* tag"
        else:
            info["boot_major"], info["boot_minor"] = parsed
            if info["dirty"]:
                info["boot_reason"] = "working tree dirty"
            else:
                info["boot_exact"] = 1
                info["boot_reason"] = ""
    else:
        boot_tag = nearest_tag(git_exe, root, BOOT_TAG_PREFIX + "*")
        parsed = parse_boot_tag(boot_tag)
        if parsed is not None:
            info["boot_tag"] = ascii_clean(boot_tag)
            info["boot_major"], info["boot_minor"] = parsed
            info["boot_reason"] = "boot tag not exact at HEAD"
        else:
            info["boot_reason"] = "no " + BOOT_TAG_PREFIX + "* tag"

    return info


def render(info):
    git_short = "{0}-g{1}".format(info["build_no"], info["hash"])
    if info["dirty"]:
        git_short += "-dirty"
    lines = [
        "// Auto-generated by gen_version.py. DO NOT EDIT. This file is git-ignored.",
        "#ifndef __VERSION_GENERATED_H__",
        "#define __VERSION_GENERATED_H__",
        "",
        '#define FW_GIT_HASH       "{0}"'.format(info["hash"]),
        '#define FW_GIT_BRANCH     "{0}"'.format(info["branch"]),
        "#define FW_GIT_BUILD_NO   {0}".format(info["build_no"]),
        "#define FW_GIT_DIRTY      {0}".format(info["dirty"]),
        '#define FW_GIT_DESCRIBE   "{0}"'.format(info["describe"]),
        '#define FW_VERSION_GIT    "{0}"'.format(git_short),
        '#define FW_BUILD_TIME     "{0}"'.format(info["build_time"]),
        # RTC首次上电/备份域掉电的初始时间(见 sPlcRtc.c RtcInitTimeDefault), 数值直取构建时刻
        "#define FW_BUILD_YEAR     {0}".format(info["build_bt"][0]),
        "#define FW_BUILD_MONTH    {0}".format(info["build_bt"][1]),
        "#define FW_BUILD_DAY      {0}".format(info["build_bt"][2]),
        "#define FW_BUILD_HOUR     {0}".format(info["build_bt"][3]),
        "#define FW_BUILD_MIN      {0}".format(info["build_bt"][4]),
        "#define FW_BUILD_SEC      {0}".format(info["build_bt"][5]),
        "",
        '#define FW_RELEASE_APP_VER   "{0}"'.format(info["app_ver"]),
        '#define FW_RELEASE_APP_TAG   "{0}"'.format(info["app_tag"]),
        "#define FW_RELEASE_APP_EXACT {0}".format(info["app_exact"]),
        "#define FW_RELEASE_BOOT_MAJOR '{0}'".format(info["boot_major"]),
        "#define FW_RELEASE_BOOT_MINOR '{0}'".format(info["boot_minor"]),
        '#define FW_RELEASE_BOOT_VER   "{0}.{1}"'.format(info["boot_major"], info["boot_minor"]),
        '#define FW_RELEASE_BOOT_TAG   "{0}"'.format(info["boot_tag"]),
        "#define FW_RELEASE_BOOT_EXACT {0}".format(info["boot_exact"]),
        "",
        "#endif",
        "",
    ]
    return "\r\n".join(lines)


def release_failures(info, target):
    # 发布门: HEAD 必须是精确 tag 且工作区干净; 只允许 app/v* 或 boot/v* 单一 tag
    failures = []
    if info["git"] == 0:
        failures.append("git unavailable")
    if info["dirty"]:
        failures.append("working tree dirty")
    if target == "app":
        if info["app_exact"] != 1:
            failures.append(info["app_reason"] or "app tag not exact at HEAD")
    elif target == "boot":
        if info["boot_exact"] != 1:
            failures.append(info["boot_reason"] or "boot tag not exact at HEAD")
    else:
        failures.append("--target required")
    return failures


def main():
    parser = argparse.ArgumentParser(description="Generate version_generated.h from Git release tags.")
    parser.add_argument("--target", choices=("app", "boot"), default=None,
                        help="build target that controls the release gate")
    parser.add_argument("--release", action="store_true",
                        help="fail if HEAD has no exact app/v* or boot/v* release tag")
    args = parser.parse_args()

    script_dir = os.path.dirname(os.path.abspath(__file__))
    root = find_repo_root(script_dir)
    git_exe = find_git()
    if not git_exe:
        # 探测不到 git 不阻断开发构建, 但必须在日志里显式告警
        print("gen_version: WARN git not found (set FW_GIT_EXE or add git to PATH), fallback dev")

    info = collect(git_exe, root)
    content = render(info)
    out_path = os.path.join(script_dir, "version_generated.h")

    # utf-8-sig 写入带 BOM, 符合工程新文件 UTF-8 BOM 约定; 行尾已统一为 CRLF
    encoded = content.encode("utf-8-sig")
    old = None
    if os.path.exists(out_path):
        with open(out_path, "rb") as handle:
            old = handle.read()
    if old != encoded:
        with open(out_path, "wb") as handle:
            handle.write(encoded)
        print("gen_version: updated -> " + out_path)
    else:
        print("gen_version: unchanged -> " + out_path)

    print("gen_version: target={0} app={1} app_tag={2} app_exact={3} "
          "boot={4}.{5} boot_tag={6} boot_exact={7} dirty={8}".format(
              args.target or "none", info["app_ver"], info["app_tag"], info["app_exact"],
              info["boot_major"], info["boot_minor"], info["boot_tag"], info["boot_exact"],
              info["dirty"]))

    release_mode = args.release or (os.environ.get("FW_RELEASE_BUILD") == "1")
    if release_mode:
        failures = release_failures(info, args.target)
        if failures:
            print("gen_version: RELEASE CHECK FAILED target={0} reason={1}".format(
                args.target or "none", "; ".join(failures)))
            return 2
        target_tag = info["app_tag"] if args.target == "app" else info["boot_tag"]
        target_ver = info["app_ver"] if args.target == "app" else "{0}.{1}".format(
            info["boot_major"], info["boot_minor"])
        print("gen_version: RELEASE CHECK PASSED target={0} tag={1} ver={2}".format(
            args.target, target_tag, target_ver))
    else:
        if args.target == "app" and info["app_exact"] != 1:
            print("gen_version: WARN app tag not exact at HEAD, version=dev")
        if args.target == "boot" and info["boot_exact"] != 1:
            print("gen_version: WARN boot tag not exact at HEAD, version from last boot tag")
    return 0


if __name__ == "__main__":
    sys.exit(main())
