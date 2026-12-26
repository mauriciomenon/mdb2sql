# Build Cache and Clean Build Policy

How to keep local iteration fast across all stacks in this repository without skipping verification or risking stale release artifacts.

## 1. Preserve build caches during normal development

Keep build directories and compiler caches intact between edits, test runs, and pre-PR reviews:

- **Rust (`rust_tauri_svelte`)**: keep `target/` and use `sccache` (`RUSTC_WRAPPER`) plus `lld-link` on Windows (enabled automatically by `rust_tauri_svelte/scripts/env_w11.ps1` when installed; opt out with `MDB2SQL_NO_SCCACHE=1` or `MDB2SQL_NO_LLD=1`). Avoid running `clean.ps1` between local edits; for local package checks, pass `-NoClean` to `build_w11_amd64.ps1`.
- **C++ / Qt 6 (`cpp_qt6`)**: keep `build/<OS>/native/<preset>/` (Ninja incremental builds + `compile_commands.json`) and use `sccache` via `CMAKE_CXX_COMPILER_LAUNCHER` when available.
- **Go (`go_wails_react`)**: keep `GOCACHE`; use `go test -short ./...` during tight edit loops (skips large 500k-row, multi-reader, and real-database Access conversion tests) and run the full `go test ./...` before opening or merging a PR.
- **Zig (`zig_imgui`)**: keep `.zig-cache/`; after `. scripts\env_w11.ps1`, run `& $zig build test` (or `zig build test` when `zig` is on `PATH`) without competing heavy compilers.
- **Python (`python_pyqt6`)**: keep `.venv/` and `.pytest_cache/`; run targeted `uv run pytest tests/<file>.py` during edits and full `uv run pytest` before PR.

## 2. When a clean build IS mandatory

Always run a clean build (`clean.ps1`, fresh CMake build dir, or `cargo clean` — never rely solely on incremental cache) in any of these cases:

1. **Final release, tag, installer, `.deb` or `.zip` packaging** (`build_w11_amd64.ps1` without `-NoClean`, `build_debian_amd64_wsl.ps1`, `release` preset in `cpp_qt6`).
2. **Toolchain, compiler, SDK, or native dependency changes**: updating `rust-toolchain.toml`, `Cargo.lock`, `go.mod` (`duckdb-go`/cgo), `build.zig.zon`, Qt kit/version, MSVC/MinGW/GCC, or `RUSTFLAGS`/`CFLAGS`/`CXXFLAGS`/linker flags.
3. **Embedded or generated artifact changes**: modifying `go:embed` payloads, `wailsjs` bindings, `build.rs`, `mdb2sql.spec`, `CMakeLists.txt` code generation, or embedded `mdbtools`/SQLite extensions when incremental rebuilds might miss stale outputs.
4. **Suspected cache corruption or unexplained link/runtime failures**.

## 3. Execution discipline

- **Do not run multiple heavy native compilations simultaneously** (e.g., `cargo test` + `zig build test` + `cmake --build` at once): saturating all cores slows every build by 2x–4x and can trigger unrelated tool timeouts.
- **Doc-only or comment-only changes**: do not trigger full native recompilation; verify with linters (`rg`, `shellcheck`, `trava_remocao_testes.py`, `gitleaks`).
- **Targeted tests while editing, full suite once before PR**: run the specific test (`-run`, `--test`, `ctest -R`) during iteration and the full suite once before pushing.
