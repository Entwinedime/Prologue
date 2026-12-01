"""Apply fixed, hash-checked callback insertions to an offline SGLang build copy."""

import argparse
import hashlib
import os
import stat
import subprocess
from pathlib import Path
from tempfile import NamedTemporaryFile

REVISION = "4e155ecc31af486c2878af4943a41c8378f69525"
PATCH_ID = "prologue-4e155ecc-callbacks-v1"
PREFIX = Path("python/sglang/srt")
FILES = {
    "managers/scheduler_pp_mixin.py": (
        "2e590966da93d01baa1e04d3338a48e5d2ae8c53c2223ae26b0ed24366a4a7fd",
        "0e9736e8f162cd3c0603862cec9d805fc41b4a777218905d4c4531931cd69d5a",
    ),
    "mem_cache/common.py": (
        "d615327ecfb27b6166a8cdbbe19ef5070d8652cd246767b0b2c7042aff446431",
        "d63e29f29cbec7ee97d6aafeda173bd0f60e1bdbbf4803b09e4148ff62835682",
    ),
    "mem_cache/allocator/paged.py": (
        "84256c4a2a0e5f22ac79e4a3f534a72588fe74f52dcc49bf72471794d8f16ba0",
        "da87ec248e8e92fe61ad56e16af0b6c267bae537408b48e6ab2d11bd720481bd",
    ),
    "hardware_backend/npu/allocator_npu.py": (
        "7bfef646d05d85a7ebfde1ddce9307861efd904d2ebdc6838f1e41d983de45b0",
        "b9f6342f404f1d7a06f0b06659e20e2e0b9ab5aba156d2e3757e61c36a3d45b9",
    ),
    "disaggregation/decode_schedule_batch_mixin.py": (
        "efe1067695905fb0ec78d713760d651e547d0953c2adde31c411575d6ce1fc6d",
        "f07cbd46832a08a8bba82e41ce3b0e077058aa8f37af7774bd2040a1209f08f6",
    ),
    "managers/scheduler_components/batch_result_processor.py": (
        "60fef89b8d93843a70e7300ebd5fa3c929fcda9171dc5eff27014d8fcf799ec5",
        "1fffa50d4104d1b518faf78dd94a66a70abd5adbe67a84e11114056d3934f74d",
    ),
}
CALLBACKS = "from prologue.integrations.frameworks.sglang.abi import native_callbacks as _prologue_callbacks\n"
MARKER = f"{CALLBACKS}__prologue_patch__ = {PATCH_ID!r}\n\n"


def _replace(source, before, after, count=1):
    if source.count(before) != count:
        raise ValueError(f"pinned native cutpoint occurs {source.count(before)} times, expected {count}: {before!r}")
    return source.replace(before, after)


def _indent(source):
    return "".join("    " + line if line.strip() else line for line in source.splitlines(keepends=True))


def _pipeline(source):
    loop = "            for mb_id in range(self.pp_loop_size):\n"
    tail = "\n            # When the server is idle, self-check and re-init some states"
    cursor = 0
    for _ in range(3):
        begin = source.index(loop, cursor)
        end = source.index(tail, begin)
        body = source[begin + len(loop):end]
        line = "                self.cur_batch: Optional[ScheduleBatch] = self.mbs[mb_id]\n"
        body = _replace(body, line, line + "                _prologue_callbacks.slot_selected(self.cur_batch)\n")
        retire = "                    self.last_mbs[next_mb_id] = self.mbs[next_mb_id]\n"
        body = _replace(body, retire, retire + "                    _prologue_callbacks.slot_retired(next_mb_id)\n")
        replacement = (
            "            for mb_id in range(self.pp_loop_size):\n"
            "                with _prologue_callbacks.pp_slot(self, _prologue_round, mb_id, self.pp_loop_size):\n"
            + _indent(body) + "            _prologue_round += 1\n"
        )
        source = source[:begin] + replacement + source[end:]
        cursor = begin + len(replacement)
    start = "        while True:\n            server_is_idle = True\n"
    source = _replace(source, start, "        _prologue_round = 0\n" + start, 3)
    launch = '        with torch.profiler.record_function("run_batch"):\n'
    return _replace(source, launch, "        _prologue_callbacks.check_launch(self, mb_id)\n" + launch)


def _prefix(source):
    begin = "        last_loc = [\n"
    finish = "        ]\n"
    start = source.index(begin) + len(begin)
    end = source.index(finish, start)
    expression, generator = source[start:end].split("\n", 1)
    if generator != "            for t in prefix_tensors\n":
        raise ValueError("unexpected prefix comprehension")
    return source[:start] + (
        "            _prologue_callbacks.prefix_value(lambda: " + expression.strip() + ", index, t, batch)\n"
        "            for index, t in enumerate(prefix_tensors)\n"
    ) + source[end:]


def _paged(source):
    loop = "    for i in range(len(prefix_lens)):\n"
    begin = source.index(loop) + len(loop)
    end = source.index("\n\nclass PagedTokenToKVPoolAllocator", begin)
    body = source[begin:end]
    for number, part in enumerate(("existing_page", "full_pages", "last_page"), start=1):
        line = f"        if num{number}:\n"
        body = _replace(body, line, line + f"            _prologue_callbacks.member_part({part!r})\n")
    wrapped = "        with _prologue_callbacks.member_scope(i, out_indices):\n" + _indent(body)
    return source[:begin] + wrapped + source[end:]


def _npu(source):
    branch = "        if num_new_pages_item < 200:\n"
    return _replace(source, branch, "        _prologue_callbacks.allocator_choice(num_new_pages_item)\n" + branch)


def _prebuilt_commit(source):
    start = source.index("        for i, req in enumerate(reqs):\n") + len("        for i, req in enumerate(reqs):\n")
    end = source.index("\n        # Set fields", start)
    observe = '            with _prologue_callbacks.prebuilt_member("prebuilt_prepare", req):\n'
    source = source[:start] + observe + _indent(source[start:end]) + source[end:]
    start = source.index("            if req.grammar is not None:\n")
    end = source.index("        last_tokens_tensor", start)
    body = source[start:end]
    accept = "                        req.grammar.accept_token(req.output_ids[-1])\n"
    body = _replace(body, accept, accept + "                        _prologue_callbacks.prebuilt_branch(_member, 1)\n")
    abort = "                        error_message, HTTPStatus.INTERNAL_SERVER_ERROR\n                    )\n"
    body = _replace(body, abort, abort + "                    _prologue_callbacks.prebuilt_branch(_member, 2)\n")
    observe = '            with _prologue_callbacks.prebuilt_member("prebuilt_commit", req) as _member:\n'
    return source[:start] + observe + _indent(body) + source[end:]


def _prebuilt_result(source):
    start = source.index("            req.time_stats.set_decode_prebuilt_finish_time()\n")
    end = source.index("                release_kv_cache(req, self.tree_cache)\n", start)
    body = (source[start:end] + "                _prologue_callbacks.prebuilt_branch(_member, 1)\n")
    body = _replace(body, "            if req.finished():\n",
                    "            finished = req.finished()\n            if finished:\n")
    observe = '            with _prologue_callbacks.prebuilt_member("prebuilt_result", req) as _member:\n'
    return source[:start] + observe + _indent(body) + "            if finished:\n" + source[end:]


def patched(name, source):
    if name.endswith("scheduler_pp_mixin.py"):
        source, marker = _pipeline(source), "import logging\n"
    elif name.endswith("common.py"):
        source, marker = _prefix(source), "import logging\n"
    elif name.endswith("paged.py"):
        source, marker = _paged(source), "import torch\n"
    elif name.endswith("decode_schedule_batch_mixin.py"):
        source, marker = _prebuilt_commit(source), "import logging\n"
    elif name.endswith("batch_result_processor.py"):
        source, marker = _prebuilt_result(source), "import logging\n"
    else:
        source, marker = _npu(source), "import torch\n"
    return _replace(source, marker, MARKER + marker)


def gitlink(repository: Path) -> str:
    result = subprocess.check_output(
        ["git", "--no-optional-locks", "ls-tree", "HEAD", "--", "third_party/sglang"],
        cwd=repository, text=True, timeout=10,
    ).split()
    if len(result) != 4 or result[:2] != ["160000", "commit"]:
        raise ValueError("third_party/sglang has no pinned gitlink")
    submodule = repository / "third_party/sglang"
    if (submodule / ".git").exists():
        checks = ["git", "--no-optional-locks", "-C", str(submodule)]
        if (subprocess.check_output([*checks, "rev-parse", "HEAD"], text=True, timeout=10).strip() != result[2]
                or subprocess.check_output([*checks, "status", "--porcelain"], timeout=10)):
            raise ValueError("the pinned SGLang checkout must be clean")
    return result[2]


def apply(tree: Path, *, revision: str) -> None:
    absolute = tree.absolute()
    tree = absolute.resolve()
    if tree != absolute or ".git" in tree.parts or any((parent / ".git").exists() and (parent / PREFIX).is_dir()
                               for parent in (tree, *tree.parents)):
        raise ValueError("SGLang patch target must be an unaliased build copy outside an SGLang checkout")
    if revision != REVISION:
        raise ValueError(f"unsupported_abi: unexpected SGLang revision {revision}")

    replacements = {}
    for name, (before, after) in FILES.items():
        path = tree / PREFIX / name
        metadata = path.lstat()
        if path.resolve() != path or not stat.S_ISREG(metadata.st_mode) or metadata.st_nlink != 1:
            raise ValueError(f"patch target is aliased: {path}")
        raw = path.read_bytes()
        digest = hashlib.sha256(raw).hexdigest()
        if digest == after:
            continue
        if digest != before:
            raise ValueError(f"unsupported_abi: upstream SHA-256 differs for {name}")
        transformed = patched(name, raw.decode("utf-8")).encode("utf-8")
        if hashlib.sha256(transformed).hexdigest() != after:
            raise ValueError(f"unsupported_abi: patched SHA-256 differs for {name}")
        replacements[path] = transformed, stat.S_IMODE(metadata.st_mode)

    staged = {}
    try:
        for path, (transformed, mode) in replacements.items():
            with NamedTemporaryFile(dir=path.parent, prefix=f".{path.name}.", delete=False) as temporary:
                staged[path] = Path(temporary.name)
                temporary.write(transformed)
                temporary.flush()
                os.fchmod(temporary.fileno(), mode)
                os.fsync(temporary.fileno())
        for path, temporary_path in staged.items():
            os.replace(temporary_path, path)
            directory = os.open(path.parent, os.O_RDONLY | os.O_DIRECTORY | os.O_CLOEXEC)
            try:
                os.fsync(directory)
            finally:
                os.close(directory)
    finally:
        for temporary_path in staged.values():
            temporary_path.unlink(missing_ok=True)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tree", type=Path)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--repository", type=Path)
    source.add_argument("--revision", help="pinned build revision when the Git object database is absent")
    args = parser.parse_args()
    apply(args.tree, revision=gitlink(args.repository) if args.repository else args.revision)


if __name__ == "__main__":
    main()
