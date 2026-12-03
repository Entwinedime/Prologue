"""Run the coarse-graph exploration example in an isolated container."""

import argparse
import shutil
import subprocess
from datetime import UTC, datetime
from pathlib import Path


def main() -> int:
    repository = Path(__file__).resolve().parents[2]
    parser = argparse.ArgumentParser(description=__doc__, allow_abbrev=False)
    parser.add_argument("--input", type=Path, default=Path(__file__).with_name("input.json"))
    parser.add_argument("--libraries", type=Path, required=True)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--binary", type=Path, default=repository / "build/coarse-graph/prologue")
    parser.add_argument("--modeling-image", default="prologue-modeling:ubuntu24.04")
    parser.add_argument("--control-image", default="prologue-control:ubuntu22.04")
    parser.add_argument("--deployment", type=Path)
    args, remaining = parser.parse_known_args()

    source, binary, libraries = (path.resolve() for path in (args.input, args.binary, args.libraries))
    stamp = datetime.now(UTC).strftime("%Y%m%dT%H%M%S.%fZ")
    output = (args.output or repository / "data" / f"{stamp}_exploration").resolve()
    if output.is_relative_to(libraries) or libraries.is_relative_to(output):
        parser.error("exploration output and published libraries must be separate")
    output.mkdir(parents=True, exist_ok=True)

    docker = shutil.which("docker")
    if docker is None:
        parser.error("docker is required to run the exploration")
    mounts = {repository / "src/python": True, repository / "src/shared": True, source: True,
              binary: True, output: False, Path("/var/run/docker.sock"): False}
    if libraries.exists():
        mounts[libraries] = True
    forwarded = list(remaining)
    if args.deployment is not None:
        deployment = args.deployment.resolve()
        mounts[deployment] = True
        forwarded.extend(("--deployment", str(deployment)))

    command = ["docker", "run", "--rm", "--init", "-i", "--runtime", "runc", "--network", "none",
               "--mount", f"type=bind,src={Path(docker).resolve()},dst=/usr/bin/docker,readonly"]
    for path, readonly in mounts.items():
        command.extend(("--mount", f"type=bind,src={path},dst={path}" + (",readonly" if readonly else "")))
    command.extend(("-w", str(repository), "-e", "PYTHONPATH=src/python", "-e", "PYTHONDONTWRITEBYTECODE=1",
                    "--entrypoint", "python3", args.control_image, "-m", "prologue", "predict", "explore",
                    "--input", str(source), "--libraries", str(libraries), "--output", str(output),
                    "--binary", str(binary), "--modeling-image", args.modeling_image,
                    "--control-image", args.control_image, *forwarded))
    return subprocess.run(command, check=False).returncode


if __name__ == "__main__":
    raise SystemExit(main())
