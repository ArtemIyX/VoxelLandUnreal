"""Run VoxelLand navigation automation headlessly and export Unreal Insights timings."""

import argparse
from collections import defaultdict
import csv
import math
from pathlib import Path
import subprocess
import tempfile


def run_unreal(editor, project, folder, test_filter, headless, companion):
    log = folder / "editor.log"
    trace = folder / "navigation.utrace"
    flags = ["-server", "-nullrhi"] if headless else ["-RenderOffscreen"]
    if companion:
        flags += [f"-Plugin={companion}", "-EnablePlugins=VoxelLandRecast"]
    else:
        flags += ["-DisablePlugins=VoxelLandRecast"]
    args = [str(editor), str(project), *flags, "-unattended", "-nosplash", "-nosound",
            "-nop4", "-trace=cpu,frame,bookmark,counters", f"-tracefile={trace}",
            f"-ExecCmds=Automation RunTests {test_filter}", "-TestExit=Automation Test Queue Empty",
            f"-ABSLOG={log}"]
    completed = subprocess.run(args, cwd=project.parent, timeout=240, stdout=subprocess.DEVNULL,
                               stderr=subprocess.DEVNULL, creationflags=subprocess.CREATE_NO_WINDOW)
    lines = log.read_text(encoding="utf-8", errors="replace").splitlines()
    results = [line for line in lines if "Test Completed. Result=" in line]
    adapter_mounted = any("LogPluginManager: Mounting " in line and line.endswith("plugin VoxelLandRecast")
                          for line in lines)
    if adapter_mounted != bool(companion):
        raise RuntimeError(f"Unexpected VoxelLandRecast mount state. See {log}")
    for line in results:
        print(line, flush=True)
    if completed.returncode or not results or any("Result={Success}" not in line for line in results):
        raise RuntimeError(f"Navigation automation failed. See {log}")
    if not trace.is_file():
        raise RuntimeError(f"Trace was not captured. See {log}")
    return trace


def percentile(samples, ratio):
    return sorted(samples)[math.ceil(len(samples) * ratio) - 1]


def report_trace(insights, trace, headless):
    report = trace.with_name("navigation-timings.csv")
    log = trace.with_name("insights.log")
    export = (f"TimingInsights.ExportTimingEvents {report} "
              "-columns=ThreadName,TimerName,StartTime,Duration -timers=*VoxelLand*,*EngineLoop*")
    command = (f'"{insights}" -OpenTraceFile="{trace}" -ABSLOG="{log}" -NoUI -AutoQuit '
               f'-ExecOnAnalysisCompleteCmd="{export}" -log')
    completed = subprocess.run(command, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                               creationflags=subprocess.CREATE_NO_WINDOW, timeout=60)
    if completed.returncode or not report.is_file():
        raise RuntimeError(f"Unreal Insights export failed. See {log}")

    timing = defaultdict(list)
    with report.open(encoding="utf-8-sig", newline="") as source:
        for row in csv.DictReader(source):
            duration = float(row["Duration"])
            if math.isfinite(duration):
                timing[(row["ThreadName"], row["TimerName"])].append(duration * 1000)
    if not any("Navigation" in name or "Recast" in name for _, name in timing):
        raise RuntimeError(f"No navigation timers were captured. See {report}")
    if headless:
        forbidden = ("RenderResourceSetup", "PCG_PublishInstances", "ChaosCook")
        work = sorted({name for _, name in timing if any(label in name for label in forbidden)})
        if work:
            raise RuntimeError(f"Unexpected headless scopes: {work}")
    for (thread, timer), samples in sorted(timing.items()):
        if "Navigation" in timer or "Recast" in timer or "EngineLoop" in timer:
            print(f"{thread} {timer}: {len(samples)} samples, p95={percentile(samples, 0.95):.3f} ms, "
                  f"max={max(samples):.3f} ms", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--engine", type=Path, required=True, help="Unreal Engine installation")
    parser.add_argument("--project", type=Path, required=True, help="Example project .uproject")
    parser.add_argument("--tests", default="VoxelLand.Navigation")
    parser.add_argument("--without-recast", action="store_true", help="Run only the core plugin")
    parser.add_argument("--editor", action="store_true", help="Run offscreen editor instead of headless server")
    args = parser.parse_args()
    binaries = args.engine.resolve() / "Engine/Binaries/Win64"
    folder = Path(tempfile.mkdtemp(prefix="voxelland_m16_profile_"))
    print(f"Artifacts: {folder}", flush=True)
    companion = None if args.without_recast else Path(__file__).resolve().with_name("VoxelLandRecast.uplugin")
    trace = run_unreal(binaries / "UnrealEditor-Cmd.exe", args.project.resolve(), folder, args.tests,
                       not args.editor, companion)
    report_trace(binaries / "UnrealInsights.exe", trace, not args.editor)


if __name__ == "__main__":
    main()
