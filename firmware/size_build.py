"""Apply the launcher's size optimization to its source-built board, filesystem and BLE libraries."""
Import("env")

def optimize_library(build, node):
    return build.Object(node, CCFLAGS=build["CCFLAGS"] + ["-flto", "-ffat-lto-objects"])

env.AddBuildMiddleware(optimize_library, "*/NimBLE-Arduino/src/*")
# M5GFX has an include-order-dependent empty filesystem mixin. Use the
# public header first throughout the LTO group so base types agree.
def optimize_board(build, node):
    flags = ["-flto", "-ffat-lto-objects"]
    if not node.srcnode().get_path().endswith("platforms/esp32/common.cpp"):
        flags += ["-include", "M5GFX.h"]
    return build.Object(node, CCFLAGS=build["CCFLAGS"] + flags)

for library in ("M5GFX", "M5Unified", "M5Cardputer"):
    env.AddBuildMiddleware(optimize_board, "*/" + library + "/src/*.cpp")

# These framework libraries are compiled from the pinned SDK sources too.
for library in ("FS", "SD"):
    env.AddBuildMiddleware(optimize_library, "*/libraries/" + library + "/src/*.cpp")
