<p align="center">
  <img alt="Dvarc Launcher" src="/program_info/org.dvarc.DvarcLauncher.svg" width="40%">
</p>

<p align="center">
  Dvarc Launcher is a custom Minecraft launcher built on top of
  <a href="https://github.com/PrismLauncher/PrismLauncher">Prism Launcher</a>, focused on
  locked, curated modpacks distributed by the Dvarc API.<br />
  <br />This is a <b>fork</b> of the MultiMC Launcher and is <b>not</b> endorsed by it.
</p>

## Downloads

- Get the latest launcher from the [Dvarc website](https://dvarc.apurc.site/download) or the
  [GitHub releases](https://github.com/devapurc/DvarcLauncher/releases).
- Development builds are published in the
  [GitHub Actions](https://github.com/devapurc/DvarcLauncher/actions) tab.

## Dvarc versions

Dvarc versions are downloaded from the Dvarc API and verified with a SHA-256 manifest on
every launch. A version can enable, independently, player-added content in these categories:

- `mods`
- `resourcepacks`
- `shaderpacks`

Categories that are not enabled stay read-only. The base files published by the pack are
always verified and repaired, so player-added content never replaces or modifies them.

In a Dvarc instance the launcher exposes the instance console and Minecraft logs, plus the
**General** and **Java** settings tabs. The Minecraft version and loader are fixed by the
pack, so the version and loader selection pages stay hidden.

## Building

See [the build instructions](https://prismlauncher.org/wiki/development/build-instructions)
for the upstream project. The Dvarc specific configuration lives in `CMakeLists.txt`
(`Launcher_DVARC_API_URL`, `Launcher_DVARC_WEB_URL`) and in
`buildconfig/BuildConfig.cpp.in`.

```bash
cmake --preset windows-msvc-local -DLauncher_APP_BINARY_NAME=dvarclauncher
cmake --build --preset windows-msvc-local --config Release --parallel
```

## Installation tokens

The first time the launcher talks to the Dvarc API it receives an installation token. The
token is what the website uses to sign in, list events and see which locked versions are
available. Open **Settings → Dvarc** in the launcher to reveal or copy it.

## License [![https://github.com/devapurc/DvarcLauncher/blob/develop/LICENSE](https://img.shields.io/badge/License-GPL--3.0--only-C4282D?logo=gnu)](LICENSE)

All launcher code is available under the GPL-3.0-only license.

The logo and related assets are under the CC BY-SA 4.0 license.
