Import("env")

from os.path import join
from pathlib import Path

framework_dir = env.PioPlatform().get_package_dir("framework-arduinoespressif32")
env.Append(
    CPPPATH=[
        join(framework_dir, "libraries", "SPI", "src"),
        join(framework_dir, "libraries", "Wire", "src"),
    ]
)

xiaozhi_dir = Path(env.subst("$PROJECT_DIR")) / "examples" / "xiaozhi"
if env["PIOENV"] == "tvibe_pager" and Path(env.subst("$PROJECT_SRC_DIR")).resolve() == xiaozhi_dir.resolve():
    voice_dir = xiaozhi_dir / "pager" / "voice"
    env.Append(LIBS=[env.File(str(voice_dir / "libpager_opus.a"))])
    env.BoardConfig().update("build.partitions", str(xiaozhi_dir / "pager" / "partitions.csv"))
    env.BoardConfig().update("build.app_partition_name", "factory")