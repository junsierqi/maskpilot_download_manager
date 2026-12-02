# Documentation index

## Usage and current scope

- [Main README](../README.md): getting started, download formats, settings, browser handoff, and source builds.
- [Support matrix](product/support-matrix.md): protocols, formats, authentication, recovery, and platform boundaries.
- [Feature mapping](product/feature-matrix.md): original goals, implementations, remaining gaps, and evidence limits.
- [Standalone priorities](product/feature-matrix.md#standalone-development-priorities): ordered local work and acceptance; fingerprint-browser integration and formal distribution are deferred.

## Development and interfaces

- [Contributing](../CONTRIBUTING.md): build/test entry points, style, commits, and Pull Requests.
- [Current architecture](architecture/overview.md): real directories, CMake targets, dependency direction, and task flow.
- [Development blueprint](DEVELOPMENT_BLUEPRINT.md): product goals, development rules, and evolution boundaries; not a list of fully delivered features.
- [Engineering decisions](architecture/decisions.md): historical design evolution; the matrices define current support.
- [Browser/native protocol](protocols/browser.md) and [task lists](protocols/task-list.md): formats, authorization, and compatibility.

## Validation and distribution

- [Testing scenarios](testing/scenarios.md): case groups, execution, and evidence requirements.
- [Current-runtime acceptance](testing/current-acceptance.md): current candidate checks, retained failures, and pending long-duration/integration work.
- [Linux acceptance](testing/linux-acceptance.md): the tested userspace/kernel, build, and local-package limits.
- [macOS acceptance entry](testing/macos-acceptance.md): recorded dual-architecture native core CI and remaining manual/release checks.
- [Historical Windows audit](testing/repository-audit.md) and [candidate acceptance](releases/acceptance.md): evidence for specific versions/environments, not qualification of every later commit.
- [Original-code license](../LICENSE) and [dependency notices](../third_party/NOTICES.md): separate project and dependency licensing/distribution materials.

The desktop starts in English and retains Simplified Chinese as a saved language choice. Documentation and GitHub contribution templates default to English. Their existence does not mean formal release, complete community settings, or all-platform validation is finished.
