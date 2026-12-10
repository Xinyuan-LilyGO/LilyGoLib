Import("env")

from os.path import join


framework_dir = env.PioPlatform().get_package_dir("framework-arduinoespressif32")
env.Append(
    CPPPATH=[
        join(framework_dir, "libraries", "SPI", "src"),
        join(framework_dir, "libraries", "Wire", "src"),
    ]
)

# The Pager Factory embeds WakeNet, a font and its private Opus codec.
if env["PIOENV"] == "tvibe_pager":
    from pathlib import Path

    factory_dir = Path(env.subst("$PROJECT_DIR")) / "examples" / "factory"
    if Path(env.subst("$PROJECT_SRC_DIR")).resolve() == factory_dir.resolve():
        voice_dir = factory_dir / "pager" / "voice"
        env.Append(LIBS=[env.File(str(voice_dir / "libpager_opus.a"))])
        env.BoardConfig().update("build.partitions", str(factory_dir / "pager" / "partitions.csv"))
        env.BoardConfig().update("build.app_partition_name", "factory")
