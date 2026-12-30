"""Tee Ninja's live status into the current checkout's build progress log."""

from contextlib import contextmanager, nullcontext
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import threading
import time

if __package__:
    from . import build_process
else:
    from decomp.tools import build_process


ENV = "FUJIMOD_BUILD_PROGRESS_LOG"
STATUS = "[%f/%t | %p | ETA %W] "
# What `ninja -d explain` writes to stderr before each line of explanation.
EXPLAIN = "ninja explain: "


def phase(label):
    if log := os.environ.get(ENV):
        with open(log, "a") as stream:
            print(time.strftime("%H:%M:%S"), label, file=stream)


@contextmanager
def session(root, label):
    """Track an entire CLI build; nested commands inherit its log path."""
    if root is None or os.environ.get(ENV):
        yield
        return
    out = Path(root).resolve() / "out"
    logs = out / "build-progress"
    logs.mkdir(parents=True, exist_ok=True)
    for old in logs.glob("build-*.log"):
        try:
            if old.stat().st_mtime < time.time() - 86400:
                old.unlink()
        except FileNotFoundError:
            pass
    with tempfile.NamedTemporaryFile(dir=logs, prefix="build-", suffix=".log", delete=False) as stream:
        log = Path(stream.name)
    os.environ[ENV] = str(log)
    try:
        phase(f"Started {label} (PID {os.getpid()})")
        with tempfile.TemporaryDirectory(dir=out, prefix=".build-progress-") as stage:
            latest = Path(stage) / "latest"
            try:
                latest.symlink_to(log.relative_to(out))
                latest.replace(out / "build-progress.log")
            except OSError:
                shutil.copyfile(log, out / "build-progress.log")
        phase("Configuring build")
        yield
    except BaseException as error:
        code = error.code if isinstance(error, SystemExit) else 1
        finish(code)
        raise
    else:
        finish(0)
    finally:
        del os.environ[ENV]


def finish(code):
    phase(f"Failed (exit {code})" if code else "Finished")


def _keep_reasons(stream, reasons, forward):
    """Move Ninja's explanations from its stderr into `reasons`; every other
    line goes on as it arrives."""
    prefix = EXPLAIN.encode()
    with stream, open(reasons, "ab") as kept:
        for line in stream:
            if line.startswith(prefix):
                kept.write(line[len(prefix):])
            else:
                forward(line)


def ninja(command, *, cwd=None, env=None, pass_fds=(), capture_output=False,
          check=True, live=False, label="Ninja", reasons=None):
    """Keep existing diagnostic capture while tee writes raw Ninja status live.

    With `reasons`, a file, the command asks Ninja to explain itself
    (`-d explain`): the explanations are appended to that file and leave
    stderr, which otherwise reads as it does without them."""
    from tools import checked_inputs

    env = checked_inputs.child_environment(env)
    log = os.environ.get(ENV)
    if not log and capture_output:
        result = build_process.run(command, cwd=cwd, env=env, pass_fds=pass_fds,
                                   stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        if reasons is not None:
            lines = result.stderr.splitlines(keepends=True)
            with open(reasons, "a") as kept:
                kept.writelines(line[len(EXPLAIN):] for line in lines if line.startswith(EXPLAIN))
            result.stderr = "".join(line for line in lines if not line.startswith(EXPLAIN))
        if check:
            result.check_returncode()
        return result
    environment = dict(os.environ if env is None else env)
    if log:
        environment["NINJA_STATUS"] = STATUS
    # The matching builder normally hides all status; its regular output
    # still goes to its own diagnostic files when progress is enabled.
    if log:
        command = [arg for arg in command if arg != "--quiet"]
    phase(label)
    # tee preserves live terminal output while retaining a failed edge's
    # diagnostics. Python reads the transcript only after Ninja has exited.
    with tempfile.TemporaryFile(mode="w+t") as transcript, (
            tempfile.TemporaryFile(mode="w+t") if capture_output else nullcontext()) as errors:
        with build_process.popen(command, cwd=cwd, env=environment, pass_fds=pass_fds, stdout=subprocess.PIPE,
                                 stderr=errors if reasons is None else subprocess.PIPE) as process:
            phase(f"Ninja launcher PID {process.pid}")
            if reasons is not None:
                forward = ((lambda line: os.write(2, line)) if errors is None
                           else (lambda line: errors.write(line.decode(errors="replace"))))
                sorting = threading.Thread(target=_keep_reasons, args=(process.stderr, reasons, forward))
                sorting.start()
            # A saved replay still needs to inspect the captured output
            # for a reconfiguration refusal. Send a copy to stderr live.
            terminal = (sys.stderr.fileno(),) if live and capture_output else ()
            record = () if capture_output else (transcript.fileno(),)
            files = [*([log] if log else []), *(f"/dev/fd/{fd}" for fd in (*terminal, *record))]
            with subprocess.Popen(["tee", "-a", *files], stdin=process.stdout,
                                  stdout=subprocess.PIPE if capture_output else None,
                                  pass_fds=(*terminal, *record), text=True) as tee:
                process.stdout.close()
                stdout, _ = tee.communicate()
            process.wait()
            if reasons is not None:
                sorting.join()
        if errors is not None:
            errors.seek(0)
        if not capture_output and process.returncode:
            transcript.seek(0)
            stdout = transcript.read()
        result = subprocess.CompletedProcess(command, process.returncode, stdout,
                                             errors.read() if errors is not None else None)
    if check:
        result.check_returncode()
    return result


if __name__ == "__main__":
    # Matching builds exec their shell after configuration to free the large
    # Python source inventory. The shell invokes this tiny launcher for Ninja.
    label, *command = sys.argv[1:]
    raise SystemExit(ninja(command, check=False, label=label).returncode)
