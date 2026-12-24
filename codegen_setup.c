/* Title config for psxrecomp/host/psxrecomp_codegen_host.
 * Wired only when the build opts into -DPSX_SETUP_WIZARD=ON. */

#include "codegen_setup.h"

#include "psxrecomp_codegen_host.h"

#include <stdio.h>
#include <stdlib.h>

static const PsxrecompCodegenHostConfig kCodegenConfig = {
    .display_name = "Rascal",
    .project_root_env = "RASCAL_PROJECT_ROOT",
    .build_dir_env = "RASCAL_BUILD_DIR",
    .force_setup_env = "RASCAL_FORCE_SETUP",
    .psxrecomp_cli_relpath = "psxrecomp/psxrecomp_cli.py",
    .seed_cfg_relpath = "game.toml",
    .game_toml_relpath = "game.toml",
    .gen_marker_relpath = "generated/SLUS_005.42_dispatch.c",
    .build_dir_name = "build-release",
    .cmake_target = "psx-runtime",
    .exe_basename = "Rascal",
    .prepare_note =
        "Uses your legal disc with the local psxrecomp SDK to generate "
        "BIOS + game C, then cmake --build. The product lives under "
        "build-release/; reopening this setup exe forwards there.",
    .prepare_note_windows =
        "Uses your legal disc with the local psxrecomp SDK to generate "
        "BIOS + game C, then quits and rebuilds via a helper. Afterward, "
        "this setup exe forwards to build-release/ (bios, mods, settings).",
    .prepare_note_no_cmake =
        "Uses your legal disc with the local psxrecomp SDK to generate "
        "BIOS + game C. Rebuild into build-release/, then relaunch this "
        "setup exe (it forwards to the product build).",
};

/* Writes one path to <dir>/<name>, or removes the file when there is no path. */
static int write_path_file(const char* dir, const char* name, const char* value) {
    char path[1200];
    const int n = snprintf(path, sizeof(path), "%s/%s", dir, name);
    if (n < 0 || (size_t)n >= sizeof(path)) return -1;
    if (!value || !value[0]) {
        remove(path);
        return 0;
    }
    FILE* f = fopen(path, "w");
    if (!f) return -1;
    const int written = fprintf(f, "%s\n", value);
    const int closed = fclose(f);
    return written > 0 && closed == 0 ? 0 : -1;
}

static int persist_setup_in_data_dir(void* ctx, const char* rom_path,
                                     const char* bios_path) {
    const char* dir = (const char*)ctx;
    const int rom = write_path_file(dir, "rom.cfg", rom_path);
    const int disc = write_path_file(dir, "disc.cfg", rom_path);
    const int bios = write_path_file(dir, "bios.cfg", bios_path);
    return rom == 0 && disc == 0 && bios == 0 ? 0 : -1;
}

void psx_game_codegen_setup_apply(RecompLauncherCGameInfo* gi) {
    psxrecomp_codegen_host_apply(gi, &kCodegenConfig);

    /* Set by packaging/macos/launch.sh. The launcher would also write the
     * player's disc and BIOS paths beside the real executable, which breaks the
     * signature of the macOS app. Write them only to the data folder instead. */
    const char* data_dir = getenv("RASCAL_DATA_DIR");
    if (data_dir && data_dir[0]) {
        gi->host_persists_paths = 1;
        gi->persist_setup = persist_setup_in_data_dir;
        gi->persist_setup_ctx = (void*)data_dir;
    }
}

void psx_game_codegen_relaunch_or_exit(const char* disc_path) {
    psxrecomp_codegen_host_relaunch_or_exit(disc_path);
}

void psx_game_codegen_forward_if_built(int argc, char** argv) {
    psxrecomp_codegen_host_forward_if_built(&kCodegenConfig, argc, argv);
}

