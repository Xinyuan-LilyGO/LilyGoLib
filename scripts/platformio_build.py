Import("env")

from os.path import join


framework_dir = env.PioPlatform().get_package_dir("framework-arduinoespressif32")
env.Append(
    CPPPATH=[
        join(framework_dir, "libraries", "SPI", "src"),
        join(framework_dir, "libraries", "Wire", "src"),
    ]
)

# The linker extracts the model, font and private Opus only when referenced.
embed_envs = ("t_embed", "t_embed_plus", "t_embed_plus_v2")
if env["PIOENV"] in embed_envs or env["PIOENV"] == "tvibe_pager":
    from pathlib import Path

    factory_dir = Path(env.subst("$PROJECT_DIR")) / "examples" / "factory"
    if Path(env.subst("$PROJECT_SRC_DIR")).resolve() == factory_dir.resolve():
        if env["PIOENV"] in embed_envs:
            # A concurrent IDE indexer can remove PlatformIO's shared .ino.cpp
            # before source discovery. Build the checked-in entry instead.
            env.Replace(SRC_FILTER=["+<*>", "-<factory.ino.cpp>"])
            env.Append(CPPDEFINES=["FACTORY_PLATFORMIO_ENTRY"])
        archive_dir = Path(env.subst("$PROJECT_DIR")) / "src" / "esp32s3"
        flags = env.ParseFlags(env.get("BUILD_FLAGS", []))
        defines = {d if isinstance(d, str) else d[0] for d in flags.get("CPPDEFINES", [])}
        if "EXCLUDE_XIAOZHI" not in defines:
            env.Append(LIBS=[env.File(str(archive_dir / name)) for name in
                             ("libpager_opus.a", "libfactory_assets.a")])
        env.BoardConfig().update("build.partitions", str(factory_dir / "partitions.csv"))
        env.BoardConfig().update("build.app_partition_name", "factory")
