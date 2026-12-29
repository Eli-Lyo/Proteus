# Contributing to Proteus

Start with the [build instructions](docs/BUILD.md) and [format reference](docs/FORMATS.md). For a security concern use [the private reporting guidance](SECURITY.md).

## Credit and forks

Proteus was originally created by [Eli-Lyo](https://github.com/Eli-Lyo). Contributors can credit their own work. Keep existing attribution notices, identify modified versions and note the changes and dates. Give independent releases their own maintainer details. See [AUTHORS.md](AUTHORS.md) for examples and the GPL section 7 terms applicable to marked files.

## Reproduce a problem

Give the Windows version, Proteus version, enabled expansions and source and target formats. Describe the expected output and the smallest steps that show the issue. Mention whether it occurs with a single checked item and in a batch. Use synthetic data with permission to share it. Remove private paths, file metadata and document contents from examples and logs.

## Submit a focused change

1. Keep format aliases and category rules in `src/core`. Preserve the input allowlist, local processing, user consent for package changes and protection of originals.
2. Use English in code and comments. Follow the existing formatting and `.clang-format`. For UI changes use Qt translation calls and review both Chinese catalogs.
3. Add a regression test for changed behavior. Run the affected CTest suites and state which optional integrations you exercised or skipped. For interface changes include a screenshot with synthetic files.
4. Update the docs and changelog. For a new dependency, identify the upstream revision, verify an archive hash and document its license and redistribution requirements.
5. Keep generated builds, logs, SDKs, signing material, credentials and personal samples out of commits.

Submit only work you have permission to distribute under the project's [GPL-3.0-only license](LICENSE). Preserve the original terms of any approved third-party material.
