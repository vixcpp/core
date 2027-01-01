# Contributing to Vix.cpp

Thank you for your interest in contributing to **Vix.cpp**,
a modern, high-performance C++ backend framework.

This document explains **how to contribute effectively**, what kinds of contributions are welcome, and the standards expected when submitting changes.

---

## Project Scope & Contribution Areas

We welcome contributions in the following areas:

- Core runtime improvements (HTTP server, routing, middleware, async model)
- Utility modules (logging, validation, JSON, configuration)
- CLI tooling (commands, UX, diagnostics, dev workflow)
- ORM and database integrations
- WebSocket and real-time components
- Documentation, guides, and examples
- Bug fixes, performance improvements, and benchmarks

If you are unsure where to start, look for issues labeled **`good first issue`** or **`devx`**.

---

## Project Philosophy

Vix.cpp aims to bring:

- FastAPI-like developer experience
- Go-like performance characteristics
- C++20/23 correctness and control

All contributions should follow these core principles:

- Clear, readable, modern C++ (C++20 minimum)
- Modular design with minimal coupling
- High performance and predictable memory usage
- Explicit behavior and well-defined ownership
- Concise, meaningful comments where needed

Simplicity and correctness are preferred over cleverness.

---

## Local Development Setup

### 1. Clone the repository

```bash
git clone https://github.com/vixcpp/vix.git
cd vix
git submodule update --init --recursive
```

### 2. Configure and build

```bash
vix build core::core --backend native
vix test core:: --backend native
```

Targets and feature conditions are declared in `modules/core/vix.toml`.
Select the exact declared target from the root workspace.

---

## Checking the build

Run a declared native regression from the root workspace, for example:

```sh
vix test core::router --backend native --fail-fast
```

Create an application target to run an HTTP service; the Core library target
itself is not an executable and does not start a server.

---

## Code Style Guidelines

Vix.cpp follows modern C++ best practices:

- Follow the C++ Core Guidelines
- Prefer explicit types over excessive `auto`
- Use namespaces consistently (`Vix::core`, `Vix::utils`, etc.)
- Avoid global state; use dependency injection or scoped singletons
- All headers must use `#pragma once` or include guards
- Header files should not include unnecessary dependencies

### Example

```cpp
namespace Vix::utils {

class Logger {
public:
    static Logger& instance();
    void info(const std::string& message);

private:
    Logger() = default;
};

} // namespace Vix::utils
```

---

## Native Build Conventions

Each component declares its sources, local dependencies, usage visibility,
platform conditions and tests in `vix.toml`. Use Engine's common policies and
preserve assertions in Release tests. Do not introduce handwritten parallel
source lists or implicit downloads. Optional providers must be explicitly
prepared and must retain their upstream licenses and provenance.

External CMake consumption retains `vix::core` through the prepared
`vix_core` source package. Its compatibility metadata is generated from the
native target graph; there is no separate internal CMake build authority.

---

## Submitting Changes

1. Fork the repository
2. Create a feature branch:

```bash
git checkout -b feat/my-feature
```

3. Make your changes and commit them:

```bash
git commit -m "feat(core): add new router handler"
```

4. Push your branch:

```bash
git push origin feat/my-feature
```

5. Open a Pull Request including:
   - A clear description of the change
   - Motivation and design decisions
   - Linked issues (if applicable)
   - Benchmarks or usage examples when relevant

---

## Testing Guidelines

All new features and fixes must include tests.

- Place unit tests under `tests/` and register them in `vix.toml`.
- Use the existing lightweight test style; keep assertions enabled in test
  targets for both Debug and Release.

Run tests with:

```bash
vix test core::router --backend native --fail-fast
```

Run commands from the root Vix workspace. Inspect `modules/core/vix.toml`
for qualified target names, feature requirements and per-test execution
policies. Test commands use Engine's native graph rather than CTest.

---

## Performance Considerations

For performance-sensitive changes, run benchmarks before submitting:

```bash
wrk -t8 -c100 -d10s http://localhost:8080/hello
```

Include results when relevant:

- Requests/sec
- Latency (avg / p99)
- Memory impact

---

## Commit Convention

Vix.cpp follows **Conventional Commits**:

| Type      | Description                    |
| --------- | ------------------------------ |
| feat:     | New feature or improvement     |
| fix:      | Bug fix                        |
| refactor: | Internal code refactoring      |
| test:     | Adding or improving tests      |
| docs:     | Documentation updates          |
| chore:    | Maintenance or tooling changes |

Examples:

```bash
feat(core): add middleware chaining support
fix(utils): prevent null pointer in UUID generator
```

---

## Communication

- Use GitHub Issues for bugs and feature proposals
- Use Pull Request discussions for design decisions
- Keep discussions technical, respectful, and focused

---

## License

By contributing to Vix.cpp, you agree that your contributions
will be licensed under the **MIT License**, the same as the main project.

---

Vix.cpp — FastAPI simplicity, Go-like speed, C++ control.

