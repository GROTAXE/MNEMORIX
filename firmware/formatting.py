"""Link just the integer sscanf implementation from the pinned Xtensa newlib.
Do not replace IDF's syscall, allocator, locking or reentrancy implementations.
"""
Import("env")
from pathlib import Path
import subprocess

out = Path(env.subst("$BUILD_DIR")) / "format"
out.mkdir(exist_ok=True, parents=True)
def tool(name, *args):
    return subprocess.check_output([env.WhereIs(env.subst(name)), *args])

archive = tool("$CC", "-fno-rtti", "-print-file-name=libc_nano.a").decode().strip()
for name in ("nano-svfscanf", "nano-vfscanf_i"):
    target = out / (name + ".o")
    data = tool("$AR", "p", archive, "lib_a-" + name + ".o")
    if not data:
        raise RuntimeError("Missing newlib formatting object")
    if not target.exists() or target.read_bytes() != data:
        target.write_bytes(data)
    env.Append(LINKFLAGS=[str(target)])

# Launcher loads only the app and determines its address and slot itself.
# Never allow an upload of this profile against the SDK's smaller CSV.
from SCons.Script import COMMAND_LINE_TARGETS
if any("upload" in name for name in COMMAND_LINE_TARGETS):
    raise RuntimeError("Launcher image only. Verify the actual Launcher slot before installation.")

def launcher_budget(source, target, env):
    capacity = int(env.GetProjectOption("custom_launcher_capacity"), 0)
    env.BoardConfig().update("upload.maximum_size", capacity)
    print("Launcher application budget %d bytes. Physical slot not verified." % capacity)

env.AddPreAction("checkprogsize", launcher_budget)

# Optimize across application translation units while retaining the pinned SDK archives.
env.Append(LINKFLAGS=["-flto", "-fuse-linker-plugin", "-Os", "-mlongcalls"])
